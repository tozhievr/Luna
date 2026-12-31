// light::sema::Session - object initialisation, construction and destruction.
// Member definitions moved verbatim out of light.sema.cppm by
// tools/split_sema.py; the class (state + declarations) lives in the primary
// interface.
module light.sema;
import std;
import light.sema.types;
import light.sema.rules;
import light.sema.vm;
import light.sema.store;
import light.sema.templates;
import light.sema.scope;
import light.sema.lowering;
import light.parser.generalized;
import light.ast.streaming;
import light.ast.streaming.diagnostics;
import light.diagnostics.broker;
import light.lexer.rules.unicode;
import light.lexer.rules.literal;
import light.lexer.types;

namespace light::sema
{
    namespace st  = ast::stream;
    namespace pg  = parser::generalized;
    namespace cfg = parser::cfg;
    using ast::ByteOffset;
    using ast::ByteRange;
    using st::FileId;

    Session::Init Session::initializer_expression(
        Tree&  tree,
        NodeId n,
        bool   record
    )
    {
        if (!n)
        {
            return {};
        }
        auto s = tree.get(n).symbol;
        auto c = tree.kids(n);
        if (s == "initializer")
        {
            if (c.size() == 1)
            {
                return initializer_expression(tree, c[0], record);
            }
            if (c.size() == 3 && tree.spelling(c[0]) == "("
                && tree.spelling(c[2]) == ")")
            {
                if (record)
                {
                    return {c[1], false, true};
                }
                auto items = tree.collect(c[1], "initializer-clause", 2);
                if (items.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "multi-argument direct initialization requires "
                        "constructors"
                    );
                }
                return {items[0], false};
            }
            fail(Error::Unsupported, "initializer shape");
        }
        if (s == "brace-or-equal-initializer")
        {
            if (c.size() == 1 && tree.get(c[0]).symbol == "braced-init-list")
            {
                return {c[0], true};
            }
            if (c.size() == 2 && tree.spelling(c[0]) == "=")
            {
                auto sub = tree.direct(c[1], "braced-init-list");
                return sub ? Init{sub, true, false, true}
                           : Init{c[1], false, false, true};
            }
        }
        fail(Error::Unsupported, "initializer alternative");
    }

    std::vector<NodeId> Session::list_elements(Tree& tree, NodeId n)
    {
        if (tree.direct(n, "designated-initializer-list"))
        {
            fail(
                Error::Unsupported,
                "designated initializer requires aggregate members"
            );
        }
        auto list = tree.direct(n, "initializer-list");
        if (!list)
        {
            return {};
        }
        for (auto tok : tree.tokens(list, opt_.max_region_nodes))
        {
            if (tree.get(tok).token == Token::Ellipsis)
            {
                fail(Error::Unsupported, "initializer pack expansion");
            }
        }
        return tree.collect(list, "initializer-clause", opt_.max_region_nodes);
    }

    void Session::check_narrowing(
        Tree&   tree,
        NodeId  expr,
        ScopeId scope,
        TypeId  from,
        TypeId  to
    )
    {
        if (types_.record(from) && types_.arithmetic(to))
        {
            fail(
                Error::Unsupported,
                "user-defined list narrowing requires result constant analysis"
            );
        }
        auto a = types_.integral(decay(types_, from)), z = types_.integral(to);
        if (!a || !z)
        {
            if (z && z->format.boolean)
            {
                auto df = decay(types_, from);
                if (types_.get(df).kind == TypeKind::Pointer
                    || types_.get(from).kind == TypeKind::MemberPointer
                    || is_nullptr(types_, from))
                {
                    fail(
                        Error::Conversion,
                        "narrowing pointer-to-bool list initialization"
                    );
                }
            }
            if (types_.floating(from) || types_.floating(to))
            {
                if (types_.floating(from) && types_.integral(to))
                {
                    fail(
                        Error::Conversion,
                        "floating to integral list narrowing"
                    );
                }
                if (!types_.floating(to))
                {
                    fail(
                        Error::Unsupported,
                        "non-arithmetic floating list conversion"
                    );
                }
                auto width = float_width(to);
                if (types_.floating(from) && float_width(from) <= width)
                {
                    return;
                }
                Builder check(opt_.lowering);
                check.immediate_context = true;
                auto v                  = expression(tree, expr, scope, check);
                auto r                  = value_reg(check, v);
                auto result             = evaluate(std::move(check), r);
                if (result.status == Status::Limit
                    || result.status == Status::Unsupported)
                {
                    fail(result.error, result.message.c_str());
                }
                if (result.status != Status::Valid)
                {
                    fail(
                        Error::Conversion,
                        "narrowing conversion of nonconstant initializer"
                    );
                }
                try
                {
                    if (auto x = std::get_if<Floating>(&result.value))
                    {
                        (void)fp::cast(*x, width);
                        return;
                    }
                    if (auto x = std::get_if<Integer>(&result.value))
                    {
                        if (fp::to_integer(
                                fp::from_integer(*x, width),
                                x->format
                            )
                            == *x)
                        {
                            return;
                        }
                    }
                }
                catch (Failure const&)
                {
                    fail(
                        Error::Conversion,
                        "narrowing floating list initialization"
                    );
                }
                fail(
                    Error::Conversion,
                    "narrowing floating list initialization"
                );
            }
            return;
        }
        auto f = a->format, t = z->format;
        if (f == t
            || (!f.sign && (!t.sign ? t.width >= f.width : t.width > f.width))
            || (f.sign && t.sign && t.width >= f.width))
        {
            return;
        }
        Builder check(opt_.lowering);
        check.immediate_context = true;
        auto v                  = expression(tree, expr, scope, check);
        auto r                  = value_reg(check, v);
        auto result             = evaluate(std::move(check), r);
        if (result.status == Status::Limit
            || result.status == Status::Unsupported)
        {
            fail(result.error, result.message.c_str());
        }
        auto x = std::get_if<Integer>(&result.value);
        if (result.status != Status::Valid || !x)
        {
            fail(
                Error::Conversion,
                "narrowing conversion of nonconstant initializer"
            );
        }
        auto y = x->cast(t);
        if (y.negative() != x->negative() || y.magnitude() != x->magnitude())
        {
            fail(Error::Conversion, "narrowing list initialization");
        }
    }

    Session::StringData Session::string_data(
        Tree&  tree,
        NodeId n,
        bool   unevaluated
    )
    {
        using namespace lexer::rules_detail;
        auto       profile = pg::SyntaxLexerProfile(graph_->profile());
        StringData out{Builtin::Char, {}};
        bool       utf8 = false;
        for (auto tok : tree.tokens(n, opt_.max_region_nodes))
        {
            auto text = tree.text(tok);
            auto h    = literal_head(text);
            if (!h.size || h.quote != '"')
            {
                fail(Error::Conflict, "expected string token");
            }
            if (h.encoding != Encoding::Ordinary
                && h.encoding != Encoding::Utf8)
            {
                fail(Error::Unsupported, "wide string encoding not lowered");
            }
            if (unevaluated && h.encoding != Encoding::Ordinary)
            {
                fail(Error::Type, "encoded unevaluated string");
            }
            utf8 |= h.encoding == Encoding::Utf8;
            if (unevaluated && !h.raw)
            {
                for (std::size_t i = h.size; i < text.size();)
                {
                    if (text[i] == '\\')
                    {
                        auto e = read_escape(text, i, profile);
                        if (e.code != diagnostics::ErrorCode::Unknown
                            || e.numeric)
                        {
                            fail(
                                Error::Type,
                                "numeric or invalid escape in unevaluated "
                                "string"
                            );
                        }
                        i += e.length;
                    }
                    else
                    {
                        ++i;
                    }
                }
            }
            auto scan  = scan_literal(text, profile, true);
            auto value = std::get_if<std::string>(&scan.value);
            if (scan.bad() || scan.length != text.size() || !value
                || scan.type == Token::UserDefinedStringLiteral)
            {
                fail(Error::Type, "invalid string literal");
            }
            if (value->size() > opt_.max_region_nodes - out.bytes.size())
            {
                fail(Error::Budget, "string code unit budget");
            }
            out.bytes += *value;
        }
        if (utf8)
        {
            out.element = Builtin::Char8;
        }
        return out;
    }

    void Session::local_array(
        Tree&       tree,
        NodeId      syntax,
        Decl const& dec,
        Spec        spec,
        TypeId      type,
        SymbolId    symbol,
        Init        init,
        ScopeId     scope,
        Builder&    b
    )
    {
        auto&         a           = types_.get(type);
        auto          leaf_elem   = type;
        std::uint64_t total_count = 1;
        while (types_.get(leaf_elem).kind == TypeKind::Array)
        {
            total_count *= types_.get(leaf_elem).extent;
            leaf_elem = types_.get(leaf_elem).element;
        }
        bool is_subarray = types_.get(a.element).kind == TypeKind::Array;
        (void)ensure_complete_record(leaf_elem);
        auto fmt      = types_.representation(leaf_elem);
        auto floating = types_.floating(leaf_elem);
        bool pointer  = types_.get(leaf_elem).kind == TypeKind::Pointer;
        bool is_rec   = types_.record(leaf_elem) != nullptr;
        if (!total_count || (!fmt && !floating && !pointer && !is_rec)
            || contains(types_.get(leaf_elem).cv, CV::Volatile))
        {
            fail(Error::Unsupported, "local array element type not lowered");
        }
        if (b.object_scopes.empty())
        {
            fail(Error::Conflict, "missing local object lifetime scope");
        }
        (void)object_layout(types_, type);
        auto p    = b.reg();
        auto n    = b.integer(Integer::make({64, false, false}, a.extent));
        auto estr = element_stride(a.element);
        if (is_subarray)
        {
            auto total_n =
                b.integer(Integer::make({64, false, false}, total_count));
            if (is_rec)
            {
                b.emit(
                    {.op  = vm::Op::Local,
                     .dst = p,
                     .a   = total_n,
                     .aux = 1u,
                     .immediate =
                         std::uint64_t(types_.unqualify(leaf_elem).slot),
                     .format = IntFormat{64, false, false}}
                );
            }
            else
            {
                b.emit(
                    {.op  = pointer    ? vm::Op::LocalPointer
                            : floating ? vm::Op::LocalFloat
                                       : vm::Op::Local,
                     .dst = p,
                     .a   = total_n,
                     .aux = floating ? float_width(leaf_elem) : 0u,
                     .immediate =
                         pointer
                             ? std::uint64_t(types_.get(leaf_elem).element.slot)
                         : floating
                             ? std::uint64_t(types_.unqualify(leaf_elem).slot)
                             : 0,
                     .format = fmt ? fmt->format : IntFormat{}}
                );
            }
            b.object_scopes.back().push_back(p);
            b.locals.emplace(symbol, p);
            auto arr_obj               = b.object(type);
            b.objects[arr_obj].address = p;
            initialize_object_impl(
                tree,
                arr_obj,
                init,
                scope,
                b,
                false,
                init.list
            );
            publish_type(syntax, type);
            publish_type(dec.name_token, type);
            publish(
                dec.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(syntax))
            );
            return;
        }
        if (is_rec)
        {
            b.emit(
                {.op        = vm::Op::Local,
                 .dst       = p,
                 .a         = n,
                 .aux       = 1u,
                 .immediate = std::uint64_t(types_.unqualify(a.element).slot),
                 .format    = IntFormat{64, false, false}}
            );
            b.object_scopes.back().push_back(p);
            b.locals.emplace(symbol, p);
            std::uint64_t i = 0;
            if (init.expression)
            {
                if (!init.list)
                {
                    fail(
                        Error::Unsupported,
                        "record array initialization requires braced list"
                    );
                }
                auto ilist = tree.direct(init.expression, "initializer-list");
                if (ilist)
                {
                    for (auto [v, expand] : argument_items(
                             tree,
                             ilist,
                             "initializer-list",
                             "initializer-clause"
                         ))
                    {
                        if (expand)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, v, scope, b))
                            {
                                if (i >= a.extent)
                                {
                                    fail(
                                        Error::Type,
                                        "too many record array initializers"
                                    );
                                }
                                auto ptr = b.binary(
                                    vm::Op::Offset,
                                    p,
                                    b.integer(
                                        Integer::make({64, false, false}, i++)
                                    ),
                                    estr
                                );
                                auto elem_obj =
                                    project_object(b, a.element, ptr);
                                if (ev.object != vm::invalid
                                    && types_.unqualify(ev.expr.type)
                                           == types_.unqualify(a.element))
                                {
                                    copy_initialize_aggregate(
                                        b,
                                        elem_obj,
                                        ev.object
                                    );
                                }
                                else
                                {
                                    auto src_obj =
                                        materialize_converting_record(
                                            b,
                                            ev,
                                            a.element
                                        );
                                    copy_initialize_aggregate(
                                        b,
                                        elem_obj,
                                        src_obj
                                    );
                                }
                                b.object_scopes.back().emplace_back(
                                    elem_obj,
                                    true
                                );
                            }
                            continue;
                        }
                        if (i >= a.extent)
                        {
                            fail(
                                Error::Type,
                                "too many record array initializers"
                            );
                        }
                        auto ptr = b.binary(
                            vm::Op::Offset,
                            p,
                            b.integer(Integer::make({64, false, false}, i++)),
                            estr
                        );
                        auto elem_obj = project_object(b, a.element, ptr);
                        initialize_object_impl(
                            tree,
                            elem_obj,
                            clause_init(tree, v),
                            scope,
                            b,
                            false,
                            true
                        );
                        b.object_scopes.back().emplace_back(elem_obj, true);
                    }
                }
            }
            // Reuse one projection for the implicit tail of plain arrays.
            // Nontrivial records still need individual destruction entries.
            auto* element = types_.record(a.element);
            if (i < a.extent && b.runtime_body && !b.immediate_context
                && element && element->aggregate && !element->is_union
                && !element->traits.user_destructor && element->bases.empty()
                && std::ranges::all_of(element->members, [&](auto const& field)
                {
                    return !field.is_bitfield && bool(types_.integral(field.type));
                }))
            {
                auto index = b.integer(Integer::make({64, false, false}, i));
                auto one = b.integer(Integer::make({64, false, false}, 1));
                auto loop = b.pc();
                auto more = b.binary(vm::Op::Lt, index, n);
                auto branch = b.emit({.op = vm::Op::Branch, .a = more});
                auto body = b.pc();
                auto ptr = b.binary(vm::Op::Offset, p, index, estr);
                auto item = project_object(b, a.element, ptr);
                initialize_object_impl(tree, item, {}, scope, b, bool(init.expression), true);
                b.move(index, b.binary(vm::Op::Add, index, one));
                b.emit({.op = vm::Op::Jump, .aux = loop});
                b.code[branch].b = body;
                b.code[branch].aux = b.pc();
                i = a.extent;
            }
            while (i < a.extent)
            {
                auto ptr = b.binary(
                    vm::Op::Offset,
                    p,
                    b.integer(Integer::make({64, false, false}, i++)),
                    estr
                );
                auto elem_obj = project_object(b, a.element, ptr);
                initialize_object_impl(
                    tree,
                    elem_obj,
                    {},
                    scope,
                    b,
                    bool(init.expression),
                    true
                );
                b.object_scopes.back().emplace_back(elem_obj, true);
            }
            publish_type(syntax, type);
            publish_type(dec.name_token, type);
            publish(
                dec.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(syntax))
            );
            return;
        }
        b.emit(
            {.op  = pointer    ? vm::Op::LocalPointer
                    : floating ? vm::Op::LocalFloat
                               : vm::Op::Local,
             .dst = p,
             .a   = n,
             .aux = floating ? float_width(a.element) : 0,
             .immediate =
                 pointer ? std::uint64_t(types_.get(a.element).element.slot)
                         : 0,
             .format = fmt ? fmt->format : IntFormat{}}
        );
        b.object_scopes.back().push_back(p);
        b.locals.emplace(symbol, p);
        if (init.expression)
        {
            auto literal = direct_string(tree, init.expression);
            if (init.list)
            {
                auto ilist = tree.direct(init.expression, "initializer-list");
                if (ilist
                    && !std::ranges::any_of(
                        tree.tokens(ilist, opt_.max_region_nodes),
                        [&](auto tk)
                        {
                            return tree.get(tk).token == Token::Ellipsis;
                        }
                    ))
                {
                    auto values = list_elements(tree, init.expression);
                    if (values.size() == 1)
                    {
                        literal = direct_string(tree, values.front());
                    }
                }
            }
            if (literal)
            {
                auto text = string_data(tree, literal);
                auto et   = types_.get(a.element);
                bool compatible =
                    et.kind == TypeKind::Builtin
                    && (et.builtin == text.element
                        || ((text.element == Builtin::Char
                             || text.element == Builtin::Char8)
                            && (et.builtin == Builtin::Char
                                || (text.element == Builtin::Char
                                    && et.builtin == Builtin::SChar)
                                || et.builtin == Builtin::UChar)));
                if (!compatible || !fmt)
                {
                    fail(
                        Error::Type,
                        "string initializer requires compatible character array"
                    );
                }
                if (text.bytes.size() >= a.extent)
                {
                    fail(
                        Error::Type,
                        "string initializer including terminator exceeds array "
                        "bound"
                    );
                }
                for (std::uint64_t i = 0; i < text.bytes.size(); ++i)
                {
                    auto value   = static_cast<unsigned char>(text.bytes[i]);
                    auto address = b.binary(
                        vm::Op::Offset,
                        p,
                        b.integer(Integer::make({64, false, false}, i)),
                        estr
                    );
                    b.emit(
                        {.op = vm::Op::Store,
                         .a  = address,
                         .b  = b.integer(Integer::make(fmt->format, value))}
                    );
                }
                auto idx = b.integer(
                         Integer::make({64, false, false}, text.bytes.size())
                     ),
                     one    = b.integer(Integer::make({64, false, false}, 1)),
                     zero   = b.integer(Integer::make(fmt->format, 0));
                auto loop   = b.pc();
                auto more   = b.binary(vm::Op::Lt, idx, n);
                auto branch = b.emit({.op = vm::Op::Branch, .a = more});
                b.code[branch].b = b.pc();
                auto address     = b.binary(vm::Op::Offset, p, idx, estr);
                b.emit({.op = vm::Op::Store, .a = address, .b = zero});
                b.move(idx, b.binary(vm::Op::Add, idx, one));
                b.emit({.op = vm::Op::Jump, .aux = loop});
                b.code[branch].aux = b.pc();
                publish_type(
                    literal,
                    types_.array(
                        types_.qualify(types_.builtin(text.element), CV::Const),
                        text.bytes.size() + 1
                    )
                );
            }
            else
            {
                if (!init.list)
                {
                    fail(
                        Error::Unsupported,
                        "array initialization requires braced list"
                    );
                }
                auto ilist = tree.direct(init.expression, "initializer-list");
                std::uint64_t i = 0;
                if (ilist)
                {
                    for (auto [v, expand] : argument_items(
                             tree,
                             ilist,
                             "initializer-list",
                             "initializer-clause"
                         ))
                    {
                        if (expand)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, v, scope, b))
                            {
                                if (i >= a.extent)
                                {
                                    fail(
                                        Error::Type,
                                        "too many array initializers"
                                    );
                                }
                                auto r   = converted(b, ev, a.element);
                                auto ptr = b.binary(
                                    vm::Op::Offset,
                                    p,
                                    b.integer(
                                        Integer::make({64, false, false}, i++)
                                    ),
                                    estr
                                );
                                b.emit({.op = vm::Op::Store, .a = ptr, .b = r});
                            }
                            continue;
                        }
                        if (i >= a.extent)
                        {
                            fail(Error::Type, "too many array initializers");
                        }
                        auto x = expression(tree, v, scope, b);
                        check_narrowing(tree, v, scope, x.expr.type, a.element);
                        auto r   = converted(b, x, a.element);
                        auto ptr = b.binary(
                            vm::Op::Offset,
                            p,
                            b.integer(Integer::make({64, false, false}, i++)),
                            estr
                        );
                        b.emit({.op = vm::Op::Store, .a = ptr, .b = r});
                    }
                }
                if (i < a.extent)
                {
                    auto idx  = b.integer(Integer::make({64, false, false}, i));
                    auto one  = b.integer(Integer::make({64, false, false}, 1));
                    auto zero = zero_value(b, a.element);
                    auto loop = b.pc();
                    auto more = b.binary(vm::Op::Lt, idx, n);
                    auto branch = b.emit({.op = vm::Op::Branch, .a = more});
                    auto body   = b.pc();
                    auto ptr    = b.binary(vm::Op::Offset, p, idx, estr);
                    b.emit({.op = vm::Op::Store, .a = ptr, .b = zero});
                    b.move(idx, b.binary(vm::Op::Add, idx, one));
                    b.emit({.op = vm::Op::Jump, .aux = loop});
                    b.code[branch].b   = body;
                    b.code[branch].aux = b.pc();
                }
            }
        }
        else if (contains(types_.get(a.element).cv, CV::Const))
        {
            fail(Error::Type, "uninitialized const array");
        }
        publish_type(syntax, type);
        publish_type(dec.name_token, type);
        publish(
            dec.name_token,
            st::Field(st::Facet::Binding),
            st::Value::node(annotation_node(syntax))
        );
    }

    std::uint32_t Session::allocate_object(
        Builder&           b,
        TypeId             type,
        bool               base_subobject,
        VirtualAllocation* graph,
        bool               canonical
    )
    {
        Depth guard(*this);
        if (b.runtime_body && !b.immediate_context && comptime_type(type))
            fail(Error::NonConstant, "__luna_consteval_context object cannot have runtime storage");
        auto  id            = b.object(type);
        b.objects[id].owned = true;
        auto& t             = types_.get(type);
        if (t.kind == TypeKind::Record)
        {
            auto* r = types_.record(type);
            if (!r)
            {
                fail(Error::Type, "incomplete local record");
            }
            if (!base_subobject && r->traits.polymorphic
                && abstract_record(type))
            {
                fail(Error::Type, "cannot instantiate abstract class");
            }
            auto root             = b.reg();
            b.objects[id].address = root;
            auto count            = r->bases.size() + r->members.size();
            if (count >= vm::invalid)
            {
                fail(Error::Budget, "record child budget");
            }
            b.emit(
                {.op  = r->is_union ? vm::Op::LocalUnion : vm::Op::LocalRecord,
                 .dst = root,
                 .aux = std::uint32_t(count),
                 .immediate = types_.unqualify(type).slot}
            );
            mark_lifetime(b, id);
            b.objects[id].is_base_subobject = base_subobject;
            VirtualAllocation local;
            bool complete = !base_subobject && !r->virtual_bases.empty();
            if (complete)
            {
                local.root = id;
                graph      = &local;
                for (auto vt : r->virtual_bases)
                {
                    auto child = allocate_object(
                        b,
                        types_.qualify(vt, t.cv),
                        true,
                        graph,
                        true
                    );
                    b.objects[id].virtual_bases.push_back(child);
                }
            }
            if (canonical)
            {
                if (!graph
                    || !graph->shared.emplace(types_.unqualify(type), id)
                            .second)
                {
                    fail(Error::Conflict, "duplicate virtual allocation");
                }
                b.emit(
                    {.op = vm::Op::OwnVirtualBase,
                     .a  = b.objects.at(graph->root).address,
                     .b  = root}
                );
            }
            auto add =
                [&](TypeId child_type, bool base, bool virtual_edge = false)
            {
                auto slot = std::uint32_t(b.objects[id].children.size());
                if (virtual_edge)
                {
                    if (!graph)
                    {
                        fail(
                            Error::Conflict,
                            "missing virtual allocation context"
                        );
                    }
                    auto found =
                        graph->shared.find(types_.unqualify(child_type));
                    if (found == graph->shared.end())
                    {
                        fail(Error::Conflict, "virtual base allocation order");
                    }
                    b.objects[id].children.push_back(found->second);
                    graph->links.push_back({id, found->second, slot});
                    return;
                }
                auto child = allocate_object(
                    b,
                    types_.qualify(child_type, t.cv),
                    base,
                    base ? graph : nullptr
                );
                b.objects[id].children.push_back(child);
                b.emit(
                    {.op        = vm::Op::Attach,
                     .a         = root,
                     .b         = b.objects[child].address,
                     .aux       = slot,
                     .immediate = base ? 1u : 0u}
                );
            };
            for (auto& base : r->bases)
            {
                add(base.type, true, base.is_virtual);
            }
            for (auto& m : r->members)
            {
                add(m.type, false);
            }
            if (complete)
            {
                for (auto link : local.links)
                {
                    b.emit(
                        {.op  = vm::Op::LinkVirtualBase,
                         .a   = b.objects.at(link.parent).address,
                         .b   = b.objects.at(link.target).address,
                         .aux = link.slot}
                    );
                }
            }
            return id;
        }
        auto          element = type;
        std::uint64_t count   = 1;
        while (types_.get(element).kind == TypeKind::Array)
        {
            count *= types_.get(element).extent;
            element = types_.get(element).element;
        }
        if (count && types_.get(element).kind == TypeKind::Record
            && types_.get(type).kind == TypeKind::Array)
        {
            auto* er = types_.record(element);
            if (!er)
            {
                fail(Error::Type, "incomplete local record array element");
            }
            if (count > 0xffffffffu)
            {
                fail(Error::Budget, "record array extent budget");
            }
            auto ecount = er->bases.size() + er->members.size();
            if (ecount >= vm::invalid)
            {
                fail(Error::Budget, "record child budget");
            }
            auto root             = b.reg();
            b.objects[id].address = root;
            b.emit(
                {.op  = er->is_union ? vm::Op::LocalUnion : vm::Op::LocalRecord,
                 .dst = root,
                 .aux = std::uint32_t(ecount),
                 .immediate =
                     std::uint64_t(types_.unqualify(element).slot)
                     | (count << 32)}
            );
            mark_lifetime(b, id);
            return id;
        }
        auto fmt      = types_.representation(element);
        bool pointer  = types_.get(element).kind == TypeKind::Pointer
                        || types_.get(element).builtin == Builtin::Nullptr
                        || supported_lref(type);
        bool floating = types_.floating(element);
        bool is_meta  = types_.get(element).kind == TypeKind::MetaInfo;
        if (!count || (!fmt && !pointer && !floating && !is_meta))
        {
            fail(
                Error::Unsupported,
                "local record leaf requires scalar or pointer storage"
            );
        }
        if (b.object_scopes.empty())
        {
            fail(Error::Conflict, "missing record lifetime scope");
        }
        auto address = b.reg();
        auto n       = b.integer(Integer::make({64, false, false}, count));
        b.emit(
            {.op  = (pointer || is_meta) ? vm::Op::LocalPointer
                    : floating           ? vm::Op::LocalFloat
                                         : vm::Op::Local,
             .dst = address,
             .a   = n,
             .aux = is_meta ? 2u : (floating ? float_width(element) : 0),
             .immediate =
                 pointer    ? std::uint64_t(types_.get(element).element.slot)
                 : floating ? std::uint64_t(types_.unqualify(element).slot)
                 : (!pointer && !floating && !is_meta
                    && t.kind == TypeKind::Builtin && t.cv == CV::None
                    && types_.integral(type))
                     ? type.slot
                     : 0,
             .format = fmt ? fmt->format : IntFormat{}}
        );
        b.objects[id].address = address;
        mark_lifetime(b, id);
        return id;
    }

    std::uint32_t Session::project_object(
        Builder&      b,
        TypeId        type,
        std::uint32_t address
    )
    {
        Depth guard(*this);
        if (address == vm::invalid)
        {
            fail(Error::Unsupported, "missing record address");
        }
        auto id               = b.object(type);
        b.objects[id].address = address;
        if (auto* r = types_.record(type))
        {
            auto count = r->bases.size() + r->members.size();
            if (count >= vm::invalid)
            {
                fail(Error::Budget, "record projection arity");
            }
            b.emit(
                {.op  = vm::Op::CheckRecord,
                 .a   = address,
                 .aux = std::uint32_t(count)}
            );
            if (r->is_union)
            {
                return id;
            }
            auto cv  = types_.get(type).cv;
            auto add = [&](TypeId t, bool is_base, bool is_mutable)
            {
                auto reg  = b.reg();
                auto slot = std::uint32_t(b.objects[id].children.size());
                b.emit(
                    {.op  = vm::Op::Project,
                     .dst = reg,
                     .a   = address,
                     .aux = slot}
                );
                // Implicit this projections follow the same cv rules as obj.field.
                auto field_cv = is_mutable ? CV(unsigned(cv) & ~unsigned(CV::Const)) : cv;
                auto child = project_object(b, types_.qualify(t, field_cv), reg);
                b.objects[child].is_base_subobject = is_base;
                b.objects[id].children.push_back(child);
            };
            for (auto& base : r->bases)
            {
                add(base.type, true, false);
            }
            for (auto& field : r->members)
            {
                add(field.type, false, field.is_mutable);
            }
        }
        return id;
    }

    void Session::fill_array(
        Builder&      b,
        std::uint32_t dst,
        std::uint32_t src,
        std::uint64_t first,
        std::uint64_t count,
        TypeId        type
    )
    {
        if (first >= count)
        {
            return;
        }
        auto i      = b.integer(Integer::make({64, false, false}, first));
        auto n      = b.integer(Integer::make({64, false, false}, count));
        auto one    = b.integer(Integer::make({64, false, false}, 1));
        auto zero   = src == vm::invalid ? zero_value(b, type) : vm::invalid;
        auto estr   = element_stride(type);
        auto loop   = b.pc();
        auto more   = b.binary(vm::Op::Lt, i, n);
        auto branch = b.emit({.op = vm::Op::Branch, .a = more});
        auto start  = b.pc();
        auto ptr    = b.binary(vm::Op::Offset, dst, i, estr);
        // A record slot is an address, not a scalar register. Copy its
        // subobjects recursively, including nested arrays.
        auto kind = types_.get(type).kind;
        if (src != vm::invalid && (kind == TypeKind::Record || kind == TypeKind::Array))
        {
            auto source = b.binary(vm::Op::Offset, src, i, estr);
            auto target = project_object(b, type, ptr);
            auto origin = project_object(b, type, source);
            copy_object(b, target, origin);
        }
        else
        {
            auto value = zero;
            if (src != vm::invalid)
            {
                auto p = b.binary(vm::Op::Offset, src, i, estr);
                value = b.reg();
                b.emit({.op = vm::Op::Load, .dst = value, .a = p});
            }
            b.emit({.op = vm::Op::Store, .a = ptr, .b = value});
        }
        b.move(i, b.binary(vm::Op::Add, i, one));
        b.emit({.op = vm::Op::Jump, .aux = loop});
        b.code[branch].b   = start;
        b.code[branch].aux = b.pc();
    }

    void Session::copy_object(Builder& b, std::uint32_t to, std::uint32_t from)
    {
        Depth guard(*this);
        auto  a = b.objects.at(to), c = b.objects.at(from);
        if (types_.unqualify(a.type) != types_.unqualify(c.type)
            || a.children.size() != c.children.size())
        {
            fail(Error::Conflict, "copy projection mismatch");
        }
        auto& t = types_.get(a.type);
        if (t.kind == TypeKind::Record)
        {
            auto* rec             = types_.record(a.type);
            auto  has_self_assign = [&](TypeId rt)
            {
                auto ut = types_.unqualify(rt);
                if (!has_method(ut, "operator="))
                {
                    return false;
                }
                for (auto* m : method_set(ut, "operator=").methods)
                {
                    auto& sig = types_.get(m->declaration.type);
                    if (sig.parameters.size() == 1
                        && types_.unqualify(
                               types_.remove_reference(sig.parameters[0])
                           ) == ut)
                    {
                        return true;
                    }
                }
                return false;
            };
            if (has_self_assign(a.type))
            {
                auto lhs = object_expr(b, to, a.type, Category::LValue);
                auto rhs = object_expr(b, from, c.type, Category::LValue);
                (void)invoke_method(
                    b,
                    lhs,
                    method_set(a.type, "operator="),
                    std::span<EvalExpr const>(&rhs, 1)
                );
                return;
            }
            if (rec && !rec->virtual_bases.empty() && !a.is_base_subobject)
            {
                auto find_v = [&](std::uint32_t root_obj, TypeId vt)
                {
                    auto                         anchor = types_.unqualify(vt);
                    std::optional<SubobjectPath> vpath;
                    walk_bases(
                        a.type,
                        [&](TypeId cand, std::span<std::uint32_t const> route)
                        {
                            if (!vpath && types_.unqualify(cand) == anchor)
                            {
                                vpath =
                                    SubobjectPath(route.begin(), route.end());
                            }
                        }
                    );
                    if (!vpath)
                    {
                        fail(Error::Conflict, "missing virtual copy path");
                    }
                    auto cur = root_obj;
                    for (auto slot : *vpath)
                    {
                        cur = b.objects.at(cur).children.at(slot);
                    }
                    return cur;
                };
                for (auto vt : rec->virtual_bases)
                {
                    auto dv                         = find_v(to, vt);
                    auto sv                         = find_v(from, vt);
                    b.objects[dv].is_base_subobject = true;
                    copy_object(b, dv, sv);
                }
            }
            for (std::size_t i = 0; i < a.children.size(); ++i)
            {
                if (rec && i < rec->bases.size() && rec->bases[i].is_virtual)
                {
                    continue;
                }
                copy_object(b, a.children[i], c.children[i]);
            }
        }
        else if (t.kind == TypeKind::Array)
        {
            fill_array(b, a.address, c.address, 0, t.extent, t.element);
        }
        else
        {
            auto r = b.reg();
            b.emit({.op = vm::Op::Load, .dst = r, .a = c.address});
            b.emit({.op = vm::Op::Store, .a = a.address, .b = r});
        }
    }

    void Session::validate_record_assignment(TypeId t)
    {
        Depth guard(*this);
        auto& type = types_.get(t);
        if (types_.reference(t) || contains(type.cv, CV::Const))
        {
            fail(
                Error::Deleted,
                "implicit assignment deleted by reference/const member"
            );
        }
        if (contains(type.cv, CV::Volatile))
        {
            fail(Error::Unsupported, "volatile member assignment");
        }
        if (type.kind == TypeKind::Array)
        {
            validate_record_assignment(type.element);
            return;
        }
        if (type.kind != TypeKind::Record)
        {
            return;
        }
        auto* def = types_.record(t);
        if (!def || def->is_union)
        {
            fail(Error::Unsupported, "union/incomplete record assignment");
        }
        if (has_method(t, "operator="))
        {
            auto ut = types_.unqualify(t);
            for (auto* m : method_set(ut, "operator=").methods)
            {
                auto& sig = types_.get(m->declaration.type);
                if (sig.parameters.size() == 1
                    && types_.unqualify(
                           types_.remove_reference(sig.parameters[0])
                       ) == ut)
                {
                    return;
                }
            }
        }
        if (auto it = record_operations_.find(type.entity);
            it != record_operations_.end()
            && std::ranges::any_of(
                it->second.constructors,
                [](auto const& c)
                {
                    return c.move;
                }
            ))
        {
            fail(
                Error::Deleted,
                "implicit copy assignment deleted by user-declared move "
                "constructor"
            );
        }
        for (auto& base : def->bases)
        {
            validate_record_assignment(base.type);
        }
        for (auto& m : def->members)
        {
            validate_record_assignment(m.type);
        }
    }

    void Session::arm_destructor(Builder& b, std::uint32_t id, bool borrowed)
    {
        if (b.suppress_cleanup)
        {
            return;
        }
        auto type = b.objects.at(id).type;
        if (types_.get(type).kind != TypeKind::Record)
        {
            return;
        }
        auto op = record_operations_.find(types_.get(type).entity);
        if (op == record_operations_.end() || !op->second.destructor)
        {
            return;
        }
        auto& d = *op->second.destructor;
        if (d.deleted())
        {
            fail(Error::Deleted, "use of deleted destructor");
        }
        if (d.access != Access::Public
            && !(b.objects.at(id).is_base_subobject && d.access == Access::Protected)
            && !member_access_context(
                b,
                types_.unqualify(type),
                d.access,
                b.objects.at(id).is_base_subobject
            ))
        {
            fail(Error::Type, "inaccessible destructor");
        }
        auto args  = member_addresses(b, id);
        auto first = b.reg();
        for (std::size_t i = 1; i < args.size(); ++i)
        {
            (void)b.reg();
        }
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            b.move(first + std::uint32_t(i), args[i]);
        }
        b.emit(
            {.op  = vm::Op::ArmCleanup,
             .a   = first,
             .b   = borrowed ? 1u : 0u,
             .aux = d.function}
        );
        b.calls = true;
    }

    void Session::copy_initialize_aggregate(
        Builder&      b,
        std::uint32_t to,
        std::uint32_t from,
        bool          root
    )
    {
        Depth guard(*this);
        auto  a = b.objects.at(to), c = b.objects.at(from);
        if (types_.unqualify(a.type) != types_.unqualify(c.type)
            || a.children.size() != c.children.size())
        {
            fail(Error::Conflict, "copy construction projection mismatch");
        }
        if (auto r = types_.record(a.type))
        {
            mark_lifetime(b, to);
            if (r->traits.user_constructor)
            {
                auto oit = record_operations_.find(types_.get(a.type).entity);
                if (oit != record_operations_.end())
                {
                    auto src_expr =
                        object_expr(b, from, c.type, Category::LValue);
                    copy_or_move_record(b, to, src_expr, oit->second, {});
                    if (!root)
                    {
                        arm_destructor(b, to);
                    }
                    return;
                }
            }
            for (auto v : a.virtual_bases)
            {
                auto anchor = types_.unqualify(b.objects.at(v).type);
                std::optional<SubobjectPath> path;
                walk_bases(
                    c.type,
                    [&](TypeId t, std::span<std::uint32_t const> route)
                    {
                        if (path || t != anchor)
                        {
                            return;
                        }
                        auto identity = subobject_identity(c.type, route);
                        if (identity.anchor == anchor
                            && identity.suffix.empty())
                        {
                            path = SubobjectPath(route.begin(), route.end());
                        }
                    }
                );
                if (!path)
                {
                    fail(
                        Error::Conflict,
                        "missing canonical virtual copy source"
                    );
                }
                auto src = from;
                for (auto slot : *path)
                {
                    if (slot >= b.objects.at(src).children.size())
                    {
                        fail(Error::Conflict, "virtual copy path");
                    }
                    src = b.objects.at(src).children[slot];
                }
                copy_initialize_aggregate(b, v, src, false);
            }
            for (std::size_t i = 0; i < a.children.size(); ++i)
            {
                if (i < r->bases.size() && r->bases[i].is_virtual)
                {
                    continue;
                }
                copy_initialize_aggregate(
                    b,
                    a.children[i],
                    c.children[i],
                    false
                );
            }
            if (!root)
            {
                arm_destructor(b, to);
            }
        }
        else
        {
            copy_object(b, to, from);
            mark_lifetime(b, to);
        }
    }

    bool Session::foldable_record(TypeId type) const
    {
        auto rec = types_.record(type);
        // Each leaf needs a separate VM result. Bound work for wide records.
        return rec && !rec->is_union && !rec->traits.polymorphic
            && !rec->traits.user_destructor && rec->bases.empty()
            && !rec->members.empty() && rec->members.size() <= 16
            && !contains(types_.get(type).cv, CV::Volatile)
            && std::ranges::all_of(rec->members, [&](auto const& field) {
                return !field.is_bitfield && types_.integral(field.type)
                    && !contains(types_.get(field.type).cv, CV::Volatile);
            });
    }

    std::vector<Integer> Session::record_constants(
        Builder& probe, std::uint32_t object, FullExpression& full)
    {
        std::vector<std::uint32_t> regs;
        for (auto child : probe.objects.at(object).children)
        {
            auto reg = probe.reg();
            probe.emit({.op = vm::Op::Load, .dst = reg,
                        .a = probe.objects.at(child).address});
            regs.push_back(reg);
        }
        full.finish();
        std::vector<Integer> values;
        for (auto reg : regs)
        {
            auto ev = evaluate(probe, reg);
            auto value = std::get_if<Integer>(&ev.value);
            if (ev.status != Status::Valid || !value) return {};
            values.push_back(*value);
        }
        return values;
    }

    void Session::store_constants(Builder& b, std::uint32_t object,
                                  std::span<Integer const> values)
    {
        auto const& children = b.objects.at(object).children;
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            auto address = b.objects.at(children.at(i)).address;
            b.emit({.op = vm::Op::Store, .a = address, .b = b.integer(values[i])});
        }
    }

    void Session::initialize_object_impl(
        Tree&         tree,
        std::uint32_t id,
        Init          init,
        ScopeId       scope,
        Builder&      b,
        bool          zero,
        bool          narrowing
    )
    {
        Depth guard(*this);
        init.expression = tree.unwrap_optional(init.expression);
        auto obj        = b.objects.at(id);
        auto type       = obj.type;
        (void)ensure_complete_record(type);
        if (b.runtime_body && !b.immediate_context && preferred_types_.contains(types_.get(type).entity)
            && foldable_record(type) && types_.record(type)->traits.user_constructor)
        {
            try
            {
                SuppressPublish guard(*this);
                Builder probe(opt_.lowering);
                probe.immediate_context = true;
                FullExpression full(*this, probe);
                auto target = allocate_object(probe, type);
                initialize_object_impl(tree, target, init, scope, probe, zero, narrowing);
                auto values = record_constants(probe, target, full);
                if (!values.empty())
                {
                    store_constants(b, id, values);
                    return;
                }
            }
            catch (Failure const& failure)
            {
                if (failure.code() != Error::NonConstant && failure.code() != Error::Unsupported)
                    throw;
            }
        }
        auto& t = types_.get(type);
        if (types_.reference(type))
        {
            if (!supported_lref(type))
            {
                fail(Error::Unsupported, "unsupported reference field");
            }
            if (init.list)
            {
                auto values = list_elements(tree, init.expression);
                if (values.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "reference list binding requires one lvalue"
                    );
                }
                init = clause_init(tree, values.front());
                if (init.list)
                {
                    fail(
                        Error::Unsupported,
                        "nested reference list initialization"
                    );
                }
            }
            if (!init.expression)
            {
                fail(Error::Type, "uninitialized reference member");
            }
            auto x = expression(tree, init.expression, scope, b);
            b.emit(
                {.op = vm::Op::Store,
                 .a  = obj.address,
                 .b  = reference_address(x, type)}
            );
            return;
        }
        if (t.kind == TypeKind::Record)
        {
            mark_lifetime(b, id);
            auto* r = types_.record(type);
            if (!r)
            {
                fail(Error::Unsupported, "unsupported record initialization");
            }
            auto try_member_default = [&](RecordMember const& m,
                                          std::uint32_t       child,
                                          bool zero_narrowing) -> bool
            {
                if (auto d = default_members_.find(m.syntax);
                    d != default_members_.end())
                {
                    initialize_leaf(b, child, {{m.type}, b.integer(d->second)});
                    return true;
                }
                if (auto fd = default_float_members_.find(m.syntax);
                    fd != default_float_members_.end())
                {
                    initialize_leaf(
                        b,
                        child,
                        {{m.type}, b.floating(fd->second)}
                    );
                    return true;
                }
                if (auto ed = default_expr_members_.find(m.syntax);
                    ed != default_expr_members_.end())
                {
                    SuppressPublish sp_guard(*this);
                    Tree            mtree(
                        *graph_,
                        graph_->info(ed->second.first).file,
                        opt_.max_region_nodes
                    );
                    auto di = initializer_expression(
                        mtree,
                        ed->second.first,
                        types_.get(m.type).kind == TypeKind::Record
                    );
                    initialize_object(mtree, child, di, ed->second.second, b);
                    return true;
                }
                if (zero_default_members_.contains(m.syntax))
                {
                    initialize_object(
                        tree,
                        child,
                        {},
                        scope,
                        b,
                        true,
                        zero_narrowing
                    );
                    return true;
                }
                return false;
            };
            if (r->is_union && !r->traits.user_constructor)
            {
                if (init.list)
                {
                    if (auto designated = tree.direct(
                            init.expression,
                            "designated-initializer-list"
                        ))
                    {
                        auto clauses = tree.collect(
                            designated,
                            "designated-initializer-clause",
                            opt_.max_region_nodes
                        );
                        if (clauses.size() != 1)
                        {
                            fail(
                                Error::Type,
                                "union designated initializer must specify "
                                "exactly one member"
                            );
                        }
                        auto d = tree.direct(clauses[0], "designator"),
                             v = tree.direct(
                                 clauses[0],
                                 "brace-or-equal-initializer"
                             );
                        if (!d || !v)
                        {
                            fail(
                                Error::Conflict,
                                "designated initializer shape"
                            );
                        }
                        auto tokens = tree.tokens(d, 3);
                        if (tokens.size() != 2
                            || tree.spelling(tokens[0]) != ".")
                        {
                            fail(Error::Conflict, "invalid designator");
                        }
                        auto name = tree.identifier(tokens[1]);
                        auto mi   = std::ranges::find_if(
                            r->members,
                            [&](auto& m)
                            {
                                return m.name == name;
                            }
                        );
                        if (mi == r->members.end())
                        {
                            fail(
                                Error::Type,
                                "designator must name direct union member"
                            );
                        }
                        auto idx = std::size_t(mi - r->members.begin());
                        publish(
                            tokens[1],
                            st::Field(st::Facet::Binding),
                            st::Value::node(mi->syntax)
                        );
                        auto act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = obj.address,
                             .aux = std::uint32_t(idx)}
                        );
                        auto uchild = idx < obj.children.size()
                                          ? obj.children[idx]
                                          : project_object(b, mi->type, act);
                        auto sub    = initializer_expression(tree, v);
                        sub.copy    = true;
                        initialize_object(
                            tree,
                            uchild,
                            sub,
                            scope,
                            b,
                            true,
                            true
                        );
                        return;
                    }
                    auto values = list_elements(tree, init.expression);
                    if (values.size() > 1)
                    {
                        fail(Error::Type, "too many initializers for union");
                    }
                    if (!r->members.empty())
                    {
                        auto act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = obj.address,
                             .aux = 0u}
                        );
                        auto uchild =
                            0 < obj.children.size()
                                ? obj.children[0]
                                : project_object(b, r->members[0].type, act);
                        Init sub = values.empty()
                                       ? Init{}
                                       : clause_init(tree, values[0]);
                        sub.copy = true;
                        initialize_object(
                            tree,
                            uchild,
                            sub,
                            scope,
                            b,
                            true,
                            true
                        );
                    }
                    return;
                }
                if (init.expression)
                {
                    fail(
                        Error::Unsupported,
                        "non-list union initialization requires union copy "
                        "semantics"
                    );
                }
                for (std::size_t i = 0; i < r->members.size(); ++i)
                {
                    if (auto d = default_members_.find(r->members[i].syntax);
                        d != default_members_.end())
                    {
                        auto act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = obj.address,
                             .aux = std::uint32_t(i)}
                        );
                        auto uchild =
                            i < obj.children.size()
                                ? obj.children[i]
                                : project_object(b, r->members[i].type, act);
                        initialize_leaf(
                            b,
                            uchild,
                            {{r->members[i].type}, b.integer(d->second)}
                        );
                        return;
                    }
                    if (zero_default_members_.contains(r->members[i].syntax))
                    {
                        auto act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = obj.address,
                             .aux = std::uint32_t(i)}
                        );
                        auto uchild =
                            i < obj.children.size()
                                ? obj.children[i]
                                : project_object(b, r->members[i].type, act);
                        initialize_object(
                            tree,
                            uchild,
                            {},
                            scope,
                            b,
                            true,
                            true
                        );
                        return;
                    }
                }
                return;
            }
            // Guaranteed copy elision (C++17/26): materialize prvalue directly
            // into target object for copy-init (`A a = A{42}`), direct-init (`A
            // a(A{42})`), and single-element list-init (`A a = {A{42}}`).
            {
                NodeId candidate{};
                if (init.expression && !init.list && !init.paren)
                {
                    candidate = init.expression;
                }
                else if (init.expression && init.paren)
                {
                    auto clauses = tree.collect(
                        init.expression,
                        "initializer-clause",
                        opt_.max_region_nodes
                    );
                    if (clauses.size() == 1)
                    {
                        candidate = clauses.front();
                    }
                }
                else if (
                    init.expression && init.list
                    && !tree.direct(
                        init.expression,
                        "designated-initializer-list"
                    )
                )
                {
                    auto vals = list_elements(tree, init.expression);
                    if (vals.size() == 1)
                    {
                        candidate = vals.front();
                    }
                }
                if (candidate)
                {
                    auto                core = candidate;
                    std::vector<NodeId> wrappers;
                    while (transparent_expression(tree.get(core).symbol))
                    {
                        auto k = tree.kids(core);
                        if (k.size() != 1)
                        {
                            break;
                        }
                        wrappers.push_back(core);
                        core = k.front();
                    }
                    if (tree.get(core).symbol == "type-conversion-expression")
                    {
                        auto [source, sub] =
                            conversion_initializer(tree, core, scope);
                        if (types_.unqualify(source) == types_.unqualify(type))
                        {
                            initialize_object_impl(tree, id, sub, scope, b);
                            auto v =
                                object_expr(b, id, type, Category::PRValue);
                            publish_expr(core, v);
                            for (auto wrapper : wrappers)
                            {
                                publish_expr(wrapper, v);
                            }
                            return;
                        }
                    }
                }
            }
            if (r->traits.user_constructor)
            {
                construct_record(tree, id, init, scope, b);
                return;
            }
            if (init.paren)
            {
                if (init.expression)
                {
                    std::vector<EvalExpr>                pvals;
                    std::vector<std::pair<NodeId, bool>> pitems;
                    if (auto il =
                            tree.direct(init.expression, "initializer-list"))
                    {
                        pitems = argument_items(
                            tree,
                            il,
                            "initializer-list",
                            "initializer-clause"
                        );
                    }
                    else if (
                        tree.get(init.expression).symbol == "expression-list"
                    )
                    {
                        for (auto a : tree.collect(
                                 init.expression,
                                 "initializer-clause",
                                 opt_.max_region_nodes
                             ))
                        {
                            pitems.emplace_back(a, false);
                        }
                    }
                    else
                    {
                        pitems.emplace_back(init.expression, false);
                    }
                    for (auto [a, ex] : pitems)
                    {
                        if (ex)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, a, scope, b))
                            {
                                pvals.push_back(std::move(ev));
                            }
                        }
                        else
                        {
                            pvals.push_back(expression(tree, a, scope, b));
                        }
                    }
                    if (pvals.empty())
                    {
                        init.paren      = false;
                        init.expression = {};
                        zero            = true;
                    }
                    else if (
                        pvals.size() == 1 && types_.record(pvals[0].expr.type)
                        && convert(types_, pvals[0].expr, type).status
                               == Status::Valid
                    )
                    {
                        auto oit = record_operations_.find(t.entity);
                        if (types_.unqualify(pvals[0].expr.type)
                                == types_.unqualify(type)
                            && oit != record_operations_.end())
                        {
                            copy_or_move_record(
                                b,
                                id,
                                pvals[0],
                                oit->second,
                                init
                            );
                        }
                        else
                        {
                            copy_initialize_aggregate(
                                b,
                                id,
                                record_source(b, pvals[0], type)
                            );
                        }
                        return;
                    }
                    else
                    {
                        if (!r->aggregate)
                        {
                            fail(
                                Error::Unsupported,
                                "parenthesized non-aggregate initialization "
                                "requires constructor"
                            );
                        }
                        if (pvals.size() > obj.children.size())
                        {
                            fail(
                                Error::Type,
                                "too many parenthesized aggregate initializers"
                            );
                        }
                        for (auto child : obj.virtual_bases)
                        {
                            initialize_object(
                                tree,
                                child,
                                {},
                                scope,
                                b,
                                true,
                                false
                            );
                        }
                        std::size_t pi = 0;
                        for (std::size_t i = 0; i < obj.children.size(); ++i)
                        {
                            if (i < r->bases.size() && r->bases[i].is_virtual)
                            {
                                continue;
                            }
                            auto child = obj.children[i];
                            auto ct    = b.objects.at(child).type;
                            if (pi < pvals.size())
                            {
                                auto& pv = pvals[pi++];
                                if (types_.reference(ct))
                                {
                                    b.emit(
                                        {.op = vm::Op::Store,
                                         .a  = b.objects.at(child).address,
                                         .b  = reference_address(pv, ct)}
                                    );
                                }
                                else if (types_.record(ct))
                                {
                                    auto c = conversion_sequence(pv.expr, ct);
                                    require(c.status, Error::Conversion);
                                    if (c.rank == ConversionRank::UserDefined)
                                    {
                                        auto src_id =
                                            materialize_converting_record(
                                                b,
                                                pv,
                                                ct
                                            );
                                        auto coit = record_operations_.find(
                                            types_.get(ct).entity
                                        );
                                        if (coit != record_operations_.end())
                                        {
                                            copy_or_move_record(
                                                b,
                                                child,
                                                object_expr(
                                                    b,
                                                    src_id,
                                                    ct,
                                                    Category::XValue
                                                ),
                                                coit->second,
                                                {}
                                            );
                                        }
                                        else
                                        {
                                            copy_initialize_aggregate(
                                                b,
                                                child,
                                                src_id
                                            );
                                        }
                                    }
                                    else if (
                                        types_.unqualify(pv.expr.type)
                                            == types_.unqualify(ct)
                                        && record_operations_.contains(
                                            types_.get(ct).entity
                                        )
                                    )
                                    {
                                        copy_or_move_record(
                                            b,
                                            child,
                                            pv,
                                            record_operations_.at(
                                                types_.get(ct).entity
                                            ),
                                            {}
                                        );
                                    }
                                    else
                                    {
                                        copy_initialize_aggregate(
                                            b,
                                            child,
                                            record_source(b, pv, ct)
                                        );
                                    }
                                    arm_destructor(b, child);
                                }
                                else
                                {
                                    initialize_leaf(b, child, pv);
                                }
                                continue;
                            }
                            if (i >= r->bases.size())
                            {
                                auto& m = r->members[i - r->bases.size()];
                                if (try_member_default(m, child, false))
                                {
                                    continue;
                                }
                            }
                            initialize_object(
                                tree,
                                child,
                                {},
                                scope,
                                b,
                                true,
                                false
                            );
                        }
                        return;
                    }
                }
                else
                {
                    init.paren = false;
                    zero       = true;
                }
            }
            if (init.expression && !init.list)
            {
                auto x = expression(tree, init.expression, scope, b);
                if (!types_.record(x.expr.type))
                {
                    fail(
                        Error::Unsupported,
                        "record copy requires a record source"
                    );
                }
                auto c = convert(types_, x.expr, type);
                require(c.status, Error::Conversion);
                auto oit = record_operations_.find(t.entity);
                if (types_.unqualify(x.expr.type) == types_.unqualify(type)
                    && oit != record_operations_.end())
                {
                    copy_or_move_record(b, id, x, oit->second, init);
                }
                else
                {
                    copy_initialize_aggregate(b, id, record_source(b, x, type));
                }
                return;
            }

            struct DesigTarget
            {
                std::string              name;
                NodeId                   syntax{};
                std::vector<std::size_t> route;
                std::size_t              order           = 0;
                std::size_t              anon_union_slot = std::size_t(-1);
            };

            auto collect_desig_targets = [&](TypeId rt)
            {
                std::vector<DesigTarget> out;
                std::size_t              ord = 0;
                auto rec_fn = [&](auto&&                   self,
                                  TypeId                   cur_t,
                                  std::vector<std::size_t> prefix,
                                  std::size_t              union_id) -> void
                {
                    auto* cr = types_.record(cur_t);
                    if (!cr)
                    {
                        return;
                    }
                    if (cr->is_union)
                    {
                        auto u_id = ord++;
                        for (std::size_t ui = 0; ui < cr->members.size(); ++ui)
                        {
                            auto r = prefix;
                            r.push_back(ui);
                            out.push_back(
                                {cr->members[ui].name,
                                 cr->members[ui].syntax,
                                 std::move(r),
                                 u_id,
                                 u_id}
                            );
                        }
                        return;
                    }
                    for (std::size_t bi = 0; bi < cr->bases.size(); ++bi)
                    {
                        auto r = prefix;
                        r.push_back(bi);
                        self(self, cr->bases[bi].type, std::move(r), union_id);
                    }
                    for (std::size_t mi = 0; mi < cr->members.size(); ++mi)
                    {
                        auto r = prefix;
                        r.push_back(cr->bases.size() + mi);
                        if (cr->members[mi].name.starts_with("__anon_union_"))
                        {
                            self(
                                self,
                                cr->members[mi].type,
                                std::move(r),
                                union_id
                            );
                        }
                        else
                        {
                            out.push_back(
                                {cr->members[mi].name,
                                 cr->members[mi].syntax,
                                 std::move(r),
                                 ord++,
                                 std::size_t(-1)}
                            );
                        }
                    }
                };
                rec_fn(rec_fn, rt, {}, std::size_t(-1));
                return out;
            };

            struct DesigAssign
            {
                std::vector<std::size_t> route;
                NodeId                   value{};
                NodeId                   designator_tok{};
                NodeId                   member_syn{};
            };

            auto init_designated_sub = [&](auto&&                       self,
                                           std::uint32_t                sub_id,
                                           TypeId                       sub_t,
                                           std::span<DesigAssign const> assigns,
                                           bool list_flag) -> void
            {
                mark_lifetime(b, sub_id);
                auto* sr   = types_.record(sub_t);
                auto& sobj = b.objects.at(sub_id);
                if (!sr)
                {
                    return;
                }
                if (sr->is_union)
                {
                    if (assigns.empty())
                    {
                        return;
                    }
                    auto ui  = assigns.front().route.front();
                    auto act = b.reg();
                    b.emit(
                        {.op  = vm::Op::ActivateUnionMember,
                         .dst = act,
                         .a   = sobj.address,
                         .aux = std::uint32_t(ui)}
                    );
                    if (assigns.front().route.size() == 1)
                    {
                        auto sub =
                            initializer_expression(tree, assigns.front().value);
                        sub.copy = true;
                        initialize_object(
                            tree,
                            sobj.children[ui],
                            sub,
                            scope,
                            b,
                            true,
                            true
                        );
                    }
                    else
                    {
                        std::vector<DesigAssign> next_a;
                        for (auto& a : assigns)
                        {
                            next_a.push_back(
                                {std::vector<std::size_t>(
                                     a.route.begin() + 1,
                                     a.route.end()
                                 ),
                                 a.value,
                                 a.designator_tok,
                                 a.member_syn}
                            );
                        }
                        self(
                            self,
                            sobj.children[ui],
                            sr->members[ui].type,
                            next_a,
                            list_flag
                        );
                    }
                    return;
                }
                std::vector<Init> sub_exp(sobj.children.size());
                std::vector<std::vector<DesigAssign>> sub_nest(
                    sobj.children.size()
                );
                for (auto& a : assigns)
                {
                    auto slot = a.route.front();
                    if (a.route.size() == 1)
                    {
                        sub_exp[slot] = initializer_expression(tree, a.value);
                    }
                    else
                    {
                        sub_nest[slot].push_back(
                            {std::vector<std::size_t>(
                                 a.route.begin() + 1,
                                 a.route.end()
                             ),
                             a.value,
                             a.designator_tok,
                             a.member_syn}
                        );
                    }
                }
                for (std::size_t si = 0; si < sobj.children.size(); ++si)
                {
                    if (si < sr->bases.size() && sr->bases[si].is_virtual)
                    {
                        continue;
                    }
                    auto child = sobj.children[si];
                    if (!sub_nest[si].empty())
                    {
                        TypeId child_t =
                            si < sr->bases.size()
                                ? sr->bases[si].type
                                : sr->members[si - sr->bases.size()].type;
                        self(self, child, child_t, sub_nest[si], list_flag);
                        continue;
                    }
                    auto value = sub_exp[si];
                    if (list_flag)
                    {
                        value.copy = true;
                    }
                    if (!value.expression && si >= sr->bases.size())
                    {
                        auto& m = sr->members[si - sr->bases.size()];
                        if (try_member_default(m, child, true))
                        {
                            continue;
                        }
                    }
                    initialize_object(
                        tree,
                        child,
                        value,
                        scope,
                        b,
                        list_flag || zero,
                        list_flag || narrowing
                    );
                }
            };
            if ((init.list || zero) && !r->aggregate)
            {
                if ((!r->traits.polymorphic && r->virtual_bases.empty())
                    || (init.list
                        && !list_elements(tree, init.expression).empty()))
                {
                    fail(
                        Error::Unsupported,
                        "non-aggregate class requires constructor selection"
                    );
                }
            }
            std::vector<Init> explicit_values(obj.children.size());
            std::vector<std::vector<DesigAssign>> nested_values(
                obj.children.size()
            );
            if (init.list)
            {
                if (auto designated = tree.direct(
                        init.expression,
                        "designated-initializer-list"
                    ))
                {
                    auto                  targets = collect_desig_targets(type);
                    std::size_t           next    = 0;
                    std::set<std::size_t> used_anon_unions;
                    if (auto pre = tree.direct(designated, "initializer-list"))
                    {
                        auto items = argument_items(
                            tree,
                            pre,
                            "initializer-list",
                            "initializer-clause"
                        );
                        if (std::ranges::any_of(
                                items,
                                [](auto x)
                                {
                                    return x.second;
                                }
                            ))
                        {
                            fail(
                                Error::Unsupported,
                                "initializer pack expansion"
                            );
                        }
                        if (items.size() > obj.children.size())
                        {
                            fail(
                                Error::Unsupported,
                                "too many initializers or brace elision "
                                "requires appertainment"
                            );
                        }
                        for (std::size_t i = 0; i < items.size(); ++i)
                        {
                            explicit_values[i] =
                                clause_init(tree, items[i].first);
                        }
                        for (auto& tg : targets)
                        {
                            if (!tg.route.empty()
                                && tg.route.front() < items.size())
                            {
                                next = std::max(next, tg.order + 1);
                            }
                        }
                    }
                    for (auto clause : tree.collect(
                             designated,
                             "designated-initializer-clause",
                             opt_.max_region_nodes
                         ))
                    {
                        auto d = tree.direct(clause, "designator"),
                             v = tree.direct(
                                 clause,
                                 "brace-or-equal-initializer"
                             );
                        if (!d || !v)
                        {
                            fail(
                                Error::Conflict,
                                "designated initializer shape"
                            );
                        }
                        auto tokens = tree.tokens(d, 3);
                        if (tokens.size() != 2
                            || tree.spelling(tokens[0]) != ".")
                        {
                            fail(Error::Conflict, "invalid designator");
                        }
                        auto name = tree.identifier(tokens[1]);
                        auto ti   = std::ranges::find_if(
                            targets,
                            [&](auto& tg)
                            {
                                return tg.name == name;
                            }
                        );
                        if (ti == targets.end())
                        {
                            fail(Error::Type, "designator must name member");
                        }
                        if (ti->anon_union_slot != std::size_t(-1))
                        {
                            if (!used_anon_unions.insert(ti->anon_union_slot)
                                     .second)
                            {
                                fail(
                                    Error::Type,
                                    "multiple designators for anonymous union"
                                );
                            }
                            if (ti->order < next)
                            {
                                fail(
                                    Error::Type,
                                    "designators must follow declaration order"
                                );
                            }
                        }
                        else if (ti->order < next)
                        {
                            fail(
                                Error::Type,
                                "designators must follow declaration order"
                            );
                        }
                        next     = ti->order + 1;
                        auto top = ti->route.front();
                        if (ti->route.size() == 1)
                        {
                            explicit_values[top] =
                                initializer_expression(tree, v);
                        }
                        else
                        {
                            nested_values[top].push_back(
                                {std::vector<std::size_t>(
                                     ti->route.begin() + 1,
                                     ti->route.end()
                                 ),
                                 v,
                                 tokens[1],
                                 ti->syntax}
                            );
                        }
                        publish(
                            tokens[1],
                            st::Field(st::Facet::Binding),
                            st::Value::node(ti->syntax)
                        );
                    }
                }
                else
                {
                    auto values = list_elements(tree, init.expression);
                    // An aggregate wrapping a single array permits elision
                    // of the inner braces. Let array initialization perform
                    // the bounds, narrowing and trailing zero-fill checks.
                    if (r->bases.empty() && r->members.size() == 1
                        && types_.get(r->members.front().type).kind == TypeKind::Array
                        && !values.empty() && !clause_init(tree, values.front()).list)
                    {
                        explicit_values[0] = init;
                        values.clear();
                    }
                    if (values.size() > obj.children.size())
                    {
                        if (std::ranges::all_of(obj.children, [&](auto id) {
                                return types_.arithmetic(b.objects.at(id).type);
                            }))
                            fail(Error::Type, "too many initializers for aggregate");
                        fail(
                            Error::Unsupported,
                            "too many initializers or brace elision requires "
                            "appertainment"
                        );
                    }
                    for (std::size_t i = 0; i < values.size(); ++i)
                    {
                        explicit_values[i] = clause_init(tree, values[i]);
                    }
                }
            }
            for (auto child : obj.virtual_bases)
            {
                initialize_object(
                    tree,
                    child,
                    {},
                    scope,
                    b,
                    init.list || zero,
                    init.list || narrowing
                );
            }
            for (std::size_t i = 0; i < obj.children.size(); ++i)
            {
                if (i < r->bases.size() && r->bases[i].is_virtual)
                {
                    continue;
                }
                auto child = obj.children[i];
                if (!nested_values[i].empty())
                {
                    TypeId ct = i < r->bases.size()
                                    ? r->bases[i].type
                                    : r->members[i - r->bases.size()].type;
                    init_designated_sub(
                        init_designated_sub,
                        child,
                        ct,
                        nested_values[i],
                        init.list || narrowing
                    );
                    continue;
                }
                auto value = explicit_values[i];
                if (init.list)
                {
                    value.copy = true;
                }
                if (!value.expression && i >= r->bases.size())
                {
                    auto& m = r->members[i - r->bases.size()];
                    if (try_member_default(m, child, true))
                    {
                        continue;
                    }
                }
                initialize_object(
                    tree,
                    child,
                    value,
                    scope,
                    b,
                    init.list || zero,
                    init.list || narrowing
                );
            }
            return;
        }
        if (t.kind == TypeKind::Array)
        {
            // Array members have storage already. Project records into that
            // storage and apply member initializers, including omitted elements.
            auto element = t.element;
            auto extent = t.extent;
            if (types_.get(element).kind == TypeKind::Record
                || types_.get(element).kind == TypeKind::Array)
            {
                if (init.expression && !init.list)
                    fail(Error::Unsupported, "record array needs braced initializer");
                auto stride = element_stride(element);
                auto project = [&](std::uint32_t index)
                {
                    auto ptr = b.binary(vm::Op::Offset, obj.address, index, stride);
                    return project_object(b, element, ptr);
                };
                std::uint64_t first = 0;
                if (init.expression)
                {
                    for (auto value : list_elements(tree, init.expression))
                    {
                        if (first >= extent)
                            fail(Error::Type, "too many record array initializers");
                        auto index = b.integer(Integer::make({64, false, false}, first++));
                        initialize_object_impl(tree, project(index), clause_init(tree, value),
                                               scope, b, false, true);
                    }
                }
                if (first < extent)
                {
                    auto index = b.integer(Integer::make({64, false, false}, first));
                    auto limit = b.integer(Integer::make({64, false, false}, extent));
                    auto one = b.integer(Integer::make({64, false, false}, 1));
                    auto loop = b.pc();
                    auto more = b.binary(vm::Op::Lt, index, limit);
                    auto branch = b.emit({.op = vm::Op::Branch, .a = more});
                    auto body = b.pc();
                    initialize_object_impl(tree, project(index), {}, scope, b,
                                           init.list || zero, true);
                    b.move(index, b.binary(vm::Op::Add, index, one));
                    b.emit({.op = vm::Op::Jump, .aux = loop});
                    b.code[branch].b = body;
                    b.code[branch].aux = b.pc();
                }
                return;
            }
            std::uint64_t count = 0;
            if (init.expression)
            {
                if (!init.list)
                {
                    fail(
                        Error::Unsupported,
                        "array member needs braced initializer or aggregate "
                        "brace elision"
                    );
                }
                auto values = list_elements(tree, init.expression);
                if (values.size() > t.extent)
                {
                    fail(Error::Type, "too many array member initializers");
                }
                for (auto value : values)
                {
                    auto sub = clause_init(tree, value);
                    if (sub.list)
                    {
                        fail(
                            Error::Unsupported,
                            "nested scalar array element braces"
                        );
                    }
                    auto x = expression(tree, value, scope, b);
                    check_narrowing(tree, value, scope, x.expr.type, t.element);
                    auto reg = converted(b, x, t.element);
                    auto ptr = element_address(b, obj.address, count++);
                    b.emit({.op = vm::Op::Store, .a = ptr, .b = reg});
                }
            }
            if (init.list || zero)
            {
                fill_array(
                    b,
                    obj.address,
                    vm::invalid,
                    count,
                    t.extent,
                    t.element
                );
            }
            else if (contains(types_.get(t.element).cv, CV::Const))
            {
                fail(Error::Type, "uninitialized const array member");
            }
            return;
        }
        if (init.list)
        {
            auto values = list_elements(tree, init.expression);
            if (values.size() > 1)
            {
                fail(Error::Type, "too many scalar member initializers");
            }
            if (values.empty())
            {
                zero = true;
                init = {};
            }
            else
            {
                init = clause_init(tree, values.front());
                if (init.list)
                {
                    fail(Error::Unsupported, "nested scalar braces");
                }
                narrowing = true;
            }
        }
        if (init.expression)
        {
            auto x = expression(tree, init.expression, scope, b);
            if (narrowing)
            {
                check_narrowing(
                    tree,
                    init.expression,
                    scope,
                    x.expr.type,
                    type
                );
            }
            initialize_leaf(b, id, x);
        }
        else if (zero)
        {
            if (t.kind == TypeKind::Pointer)
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::Null, .dst = r});
                initialize_leaf(b, id, {{type}, r});
            }
            else
            {
                initialize_leaf(b, id, {{type}, zero_value(b, type)});
            }
        }
        else if (t.kind == TypeKind::MetaInfo)
        {
            initialize_leaf(b, id, {{type}, zero_value(b, type)});
        }
        else if (contains(t.cv, CV::Const))
        {
            fail(Error::Type, "uninitialized const data member");
        }
    }

    void Session::copy_or_move_record(
        Builder&                b,
        std::uint32_t           id,
        EvalExpr const&         source,
        RecordOperations const& ops,
        Init                    init
    )
    {
        auto type = b.objects.at(id).type;
        auto cv   = types_.get(source.expr.type).cv;
        if (contains(cv, CV::Volatile))
        {
            fail(Error::Unsupported, "volatile record copy/move");
        }
        auto contains_union = [&](auto&& self, TypeId rt) -> bool
        {
            while (types_.get(rt).kind == TypeKind::Array)
            {
                rt = types_.get(rt).element;
            }
            if (auto* r = types_.record(rt))
            {
                if (r->is_union)
                {
                    return true;
                }
                for (auto& bs : r->bases)
                {
                    if (self(self, bs.type))
                    {
                        return true;
                    }
                }
                for (auto& m : r->members)
                {
                    if (self(self, m.type))
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        bool has_copy_or_move = std::ranges::any_of(
            ops.constructors,
            [](auto const& c)
            {
                return (c.copy || c.move) && !c.deleted();
            }
        );
        if (source.expr.category == Category::PRValue
            && source.object != vm::invalid
            && types_.unqualify(source.expr.type) == types_.unqualify(type)
            && !(contains_union(contains_union, type) && has_copy_or_move))
        {
            auto elide_copy =
                [&](auto&& self, std::uint32_t to, std::uint32_t from) -> void
            {
                auto a = b.objects.at(to), c = b.objects.at(from);
                if (types_.unqualify(a.type) != types_.unqualify(c.type)
                    || a.children.size() != c.children.size())
                {
                    fail(Error::Conflict, "elided prvalue projection mismatch");
                }
                auto& ty = types_.get(a.type);
                mark_lifetime(b, to);
                if (ty.kind == TypeKind::Record)
                {
                    auto* rec = types_.record(a.type);
                    for (std::size_t j = 0; j < a.virtual_bases.size(); ++j)
                        self(self, a.virtual_bases[j], c.virtual_bases.at(j));
                    for (std::size_t i = 0; i < a.children.size(); ++i)
                    {
                        if (rec && i < rec->bases.size()
                            && rec->bases[i].is_virtual)
                        {
                            continue;
                        }
                        self(self, a.children[i], c.children[i]);
                    }
                }
                else if (ty.kind == TypeKind::Array)
                {
                    fill_array(
                        b,
                        a.address,
                        c.address,
                        0,
                        ty.extent,
                        ty.element
                    );
                }
                else
                {
                    auto r = b.reg();
                    b.emit({.op = vm::Op::Load, .dst = r, .a = c.address});
                    b.emit({.op = vm::Op::Store, .a = a.address, .b = r});
                }
            };
            elide_copy(elide_copy, id, source.object);
            std::erase(b.temporaries, source.object);
            return;
        }
        bool                 lv = source.expr.category == Category::LValue,
                             cn = contains(cv, CV::Const);
        SpecialMember const* selected = nullptr;
        int                  best     = 10;
        bool                 any_copy = false, any_move = false;
        for (auto& c : ops.constructors)
        {
            if (!c.copy && !c.move)
            {
                continue;
            }
            any_copy |= c.copy;
            any_move |= c.move;
            if (init.copy && !init.list && c.explicit_)
            {
                continue;
            }
            auto ref = types_.get(types_.get(c.signature).parameters.front());
            bool param_const = contains(types_.get(ref.element).cv, CV::Const);
            int  rank        = 10;
            if (c.move)
            {
                if (!lv && !cn)
                {
                    rank = 0;
                }
            }
            else if (lv)
            {
                if (!param_const && !cn)
                {
                    rank = 0;
                }
                else if (param_const)
                {
                    rank = 1;
                }
            }
            else if (param_const)
            {
                rank = 1;
            }
            if (rank < best)
            {
                selected = &c;
                best     = rank;
            }
            else if (rank < 10 && rank == best)
            {
                fail(
                    Error::Ambiguous,
                    "ambiguous same-class copy/move construction"
                );
            }
        }
        // An implicit copy constructor is declared when no copy is
        // user-declared; it is deleted if a move constructor was user-declared.
        // Implicit move, when present, is observationally identical to scalar
        // projection copy.
        auto memberwise_construct = [&](bool move_children)
        {
            auto  a = b.objects.at(id), c = b.objects.at(source.object);
            auto* r = types_.record(type);
            mark_lifetime(b, id);
            // Shared virtual bases belong to the most-derived object.
            for (std::size_t j = 0; j < a.virtual_bases.size(); ++j)
                copy_initialize_aggregate(b, a.virtual_bases[j], c.virtual_bases.at(j), false);
            for (std::size_t i = 0; i < a.children.size(); ++i)
            {
                if (r && i < r->bases.size() && r->bases[i].is_virtual)
                {
                    continue;
                }
                auto ct = b.objects.at(a.children[i]).type;
                if (move_children && types_.record(ct))
                {
                    auto cit = record_operations_.find(types_.get(ct).entity);
                    if (cit != record_operations_.end())
                    {
                        auto cs = object_expr(
                            b,
                            c.children[i],
                            b.objects.at(c.children[i]).type,
                            Category::XValue
                        );
                        copy_or_move_record(
                            b,
                            a.children[i],
                            cs,
                            cit->second,
                            {}
                        );
                        arm_destructor(b, a.children[i]);
                        continue;
                    }
                }
                copy_initialize_aggregate(
                    b,
                    a.children[i],
                    c.children[i],
                    false
                );
            }
        };
        if (!any_copy && best > 1)
        {
            if (any_move)
            {
                fail(
                    Error::Deleted,
                    "implicit copy constructor deleted by user-declared move"
                );
            }
            memberwise_construct(!lv && !cn);
            return;
        }
        if (!selected)
        {
            fail(
                Error::NoCandidate,
                "no viable same-class copy/move constructor"
            );
        }
        if (init.copy && selected->explicit_)
        {
            fail(
                Error::Conversion,
                "explicit copy/move selected in copy initialization"
            );
        }
        if (selected->deleted())
        {
            fail(Error::Deleted, "use of deleted copy/move constructor");
        }
        if (selected->access != Access::Public
            && !member_access_context(
                b,
                types_.unqualify(type),
                selected->access,
                b.objects.at(id).is_base_subobject
            ))
        {
            fail(Error::Type, "inaccessible copy/move constructor");
        }
        if (types_.unqualify(source.expr.type) != types_.unqualify(type))
        {
            fail(Error::Conflict, "copy/move type mismatch");
        }
        if (selected->body == SpecialBody::Compound
            || !types_.record(type)->virtual_bases.empty())
        {
            auto args = ctor_addresses(b, id);
            args.push_back(b.objects.at(source.object).address);
            (void)hidden_call(b, selected->function, args);
        }
        else
        {
            memberwise_construct(selected->move);
        }
    }

    std::uint32_t Session::construct_record(
        Tree&         tree,
        std::uint32_t id,
        Init          init,
        ScopeId       scope,
        Builder&      b,
        bool          delegating
    )
    {
        init.expression = tree.unwrap_optional(init.expression);
        auto type       = b.objects.at(id).type;
        auto ops_it     = record_operations_.find(types_.get(type).entity);
        if (ops_it == record_operations_.end())
        {
            fail(Error::Conflict, "record operations not registered");
        }
        auto&                                ops = ops_it->second;
        std::vector<std::pair<NodeId, bool>> arg_items;
        if (init.expression)
        {
            if (init.list)
            {
                for (auto a : list_elements(tree, init.expression))
                {
                    arg_items.emplace_back(a, false);
                }
            }
            else if (init.paren)
            {
                if (auto il = tree.direct(init.expression, "initializer-list"))
                {
                    arg_items = argument_items(
                        tree,
                        il,
                        "initializer-list",
                        "initializer-clause"
                    );
                }
                else
                {
                    for (auto a : tree.collect(
                             init.expression,
                             "initializer-clause",
                             opt_.max_region_nodes
                         ))
                    {
                        arg_items.emplace_back(a, false);
                    }
                }
            }
            else
            {
                arg_items.emplace_back(init.expression, false);
            }
        }
        std::vector<NodeId> arguments;
        for (auto [a, ex] : arg_items)
        {
            if (!ex)
            {
                arguments.push_back(a);
            }
        }
        // C++26 [over.match.list]: synthesize std::initializer_list<E> for
        // braced-init-list when a matching ctor exists
        if (init.list && !arguments.empty() && !delegating)
        {
            SpecialMember const* il_ctor = nullptr;
            TypeId               il_type{};
            TypeId               il_elem{};
            for (auto& c : ops.constructors)
            {
                if (c.copy || c.move || c.deleted())
                {
                    continue;
                }
                auto& ps = types_.get(c.signature).parameters;
                if (ps.empty())
                {
                    continue;
                }
                auto p0  = types_.unqualify(types_.remove_reference(ps[0]));
                auto sit = record_specialization_info_.find(p0);
                if (sit == record_specialization_info_.end()
                    || sit->second.args.size() != 1
                    || sit->second.args[0].kind != templates::ArgKind::Type)
                {
                    continue;
                }
                if (scopes_.get(sit->second.primary).name != "initializer_list")
                {
                    continue;
                }
                std::size_t dcnt = 0;
                if (auto dit = ctor_default_exprs_.find(c.function);
                    dit != ctor_default_exprs_.end())
                {
                    dcnt = std::size_t(
                        std::ranges::count_if(
                            dit->second,
                            [](auto const& p)
                            {
                                return bool(p.first);
                            }
                        )
                    );
                }
                if (ps.size() - dcnt <= 1)
                {
                    il_ctor = &c;
                    il_type = p0;
                    il_elem = sit->second.args[0].type;
                    break;
                }
            }
            if (il_ctor)
            {
                auto ent = graph_->create(ast::NodeKind::TypeId);
                raw_publish(
                    ent,
                    st::Field(st::Facet::SyntaxClosed),
                    st::Value::boolean(true)
                );
                raw_publish(
                    ent,
                    st::Field(st::Facet::Binding),
                    st::Value::node(init.expression)
                );
                auto backing_t = types_.nominal(TypeKind::Record, ent);
                std::vector<RecordMember> bfields;
                bfields.reserve(arguments.size());
                for (std::size_t i = 0; i < arguments.size(); ++i)
                {
                    auto fn = graph_->create(ast::NodeKind::FieldDeclaration);
                    raw_publish(
                        fn,
                        st::Field(st::Facet::SyntaxClosed),
                        st::Value::boolean(true)
                    );
                    raw_publish(
                        fn,
                        st::Field(st::Facet::Binding),
                        st::Value::node(arguments[i])
                    );
                    bfields.push_back(
                        {"e" + std::to_string(i), il_elem, fn, Access::Public}
                    );
                }
                (void)
                    types_.define_record(backing_t, false, std::move(bfields));
                auto backing_obj = temporary_object(b, backing_t);
                for (std::size_t i = 0; i < arguments.size(); ++i)
                {
                    auto cid = b.objects.at(backing_obj).children.at(i);
                    auto sub = clause_init(tree, arguments[i]);
                    sub.copy = true;
                    initialize_object(tree, cid, sub, scope, b);
                }
                b.temporaries.push_back(backing_obj);
                auto const_e_ptr =
                    types_.pointer(types_.qualify(il_elem, CV::Const));
                auto first_ptr = b.ptr_cast(
                    b.objects.at(backing_obj).address,
                    const_e_ptr,
                    0
                );
                auto last_ptr = b.binary(
                    vm::Op::Offset,
                    first_ptr,
                    b.integer(
                        Integer::make({64, false, false}, arguments.size())
                    ),
                    element_stride(il_elem)
                );
                auto il_obj = temporary_object(b, il_type);
                b.emit(
                    {.op = vm::Op::Store,
                     .a  = b.objects.at(b.objects.at(il_obj).children.at(0))
                               .address,
                     .b  = first_ptr}
                );
                b.emit(
                    {.op = vm::Op::Store,
                     .a  = b.objects.at(b.objects.at(il_obj).children.at(1))
                               .address,
                     .b  = last_ptr}
                );
                b.temporaries.push_back(il_obj);
                auto args = ctor_addresses(b, id);
                args.push_back(b.objects.at(il_obj).address);
                auto& params = types_.get(il_ctor->signature).parameters;
                if (params.size() > 1)
                {
                    auto dit = ctor_default_exprs_.find(il_ctor->function);
                    if (dit == ctor_default_exprs_.end())
                    {
                        fail(
                            Error::Type,
                            "missing initializer_list constructor default "
                            "argument"
                        );
                    }
                    for (std::size_t idx = 1; idx < params.size(); ++idx)
                    {
                        auto [dnode, dscope] = dit->second.at(idx);
                        SuppressPublish sp_guard(*this);
                        Tree            dtree(
                            *graph_,
                            graph_->info(dnode).file,
                            opt_.max_region_nodes
                        );
                        auto dv = expression(dtree, dnode, dscope, b);
                        if (types_.get(params[idx]).kind == TypeKind::Record)
                        {
                            auto rid = record_source(b, dv, params[idx]);
                            args.push_back(b.objects.at(rid).address);
                        }
                        else
                        {
                            args.push_back(converted(b, dv, params[idx]));
                        }
                    }
                }
                (void)hidden_call(b, il_ctor->function, args);
                return il_ctor->function;
            }
        }
        // Native C++29 string interpolation in exception constructors (e.g.
        // `std::runtime_error("msg {x}")`)
        std::vector<EvalExpr> values;
        std::vector<Expr>     exprs;
        if (arg_items.size() == 1 && !arg_items[0].second && !delegating)
        {
            auto rname = reflection_identifier({ReflectKind::Type, type});
            if (rname == "runtime_error" || rname == "logic_error"
                || rname == "invalid_argument" || rname == "out_of_range"
                || rname == "domain_error" || rname == "length_error"
                || rname == "overflow_error" || rname == "underflow_error"
                || rname == "range_error")
            {
                std::string           fmt_out;
                std::vector<EvalExpr> extra_vals;
                if (try_expand_interpolated_string(
                        tree,
                        arg_items[0].first,
                        scope,
                        b,
                        fmt_out,
                        extra_vals
                    ))
                {
                    if (auto formatted = invoke_format_string(
                            fmt_out,
                            std::move(extra_vals),
                            scope,
                            b,
                            tree.get(arg_items[0].first).span.range.begin
                        ))
                    {
                        values.push_back(*formatted);
                        exprs.push_back(formatted->expr);
                        arg_items.clear();
                    }
                }
            }
        }
        for (auto [n, expand] : arg_items)
        {
            if (expand)
            {
                for (auto& x : expand_pack_argument(tree, n, scope, b))
                {
                    if (x.object != vm::invalid
                        && types_.get(x.expr.type).kind == TypeKind::Record)
                    {
                        values.push_back(x);
                        exprs.push_back(x.expr);
                        continue;
                    }
                    auto reg = value_reg(b, x);
                    if (reg == vm::invalid)
                    {
                        fail(
                            Error::Unsupported,
                            "constructor pack argument lacks VM value"
                        );
                    }
                    auto save = b.reg();
                    b.move(save, reg);
                    x.reg = save;
                    values.push_back(x);
                    exprs.push_back(x.expr);
                }
                continue;
            }
            auto sub = clause_init(tree, n);
            if (sub.list)
            {
                fail(Error::Unsupported, "nested constructor list argument");
            }
            auto x = expression(tree, n, scope, b);
            if (x.object != vm::invalid
                && types_.get(x.expr.type).kind == TypeKind::Record)
            {
                if (arg_items.size() == 1
                    && types_.unqualify(x.expr.type) == types_.unqualify(type))
                {
                    if (delegating)
                    {
                        fail(Error::Unsupported, "delegating copy constructor");
                    }
                    copy_or_move_record(b, id, x, ops, init);
                    return vm::invalid;
                }
                values.push_back(x);
                exprs.push_back(x.expr);
                continue;
            }
            auto reg = value_reg(b, x);
            if (reg == vm::invalid)
            {
                fail(Error::Unsupported, "constructor argument lacks VM value");
            }
            auto save = b.reg();
            b.move(save, reg);
            x.reg = save;
            values.push_back(x);
            exprs.push_back(x.expr);
        }
        if (values.size() == 1 && values[0].object != vm::invalid
            && types_.unqualify(values[0].expr.type) == types_.unqualify(type)
            && !delegating)
        {
            copy_or_move_record(b, id, values[0], ops, init);
            return vm::invalid;
        }
        std::vector<Candidate> candidates;
        for (std::size_t i = 0; i < ops.constructors.size(); ++i)
        {
            auto& c = ops.constructors[i];
            if (!c.copy && !c.move
                && (!init.copy || init.list || !init.expression
                    || !c.explicit_))
            {
                std::size_t dcnt = 0;
                if (auto dit = ctor_default_exprs_.find(c.function);
                    dit != ctor_default_exprs_.end())
                {
                    dcnt = std::size_t(
                        std::ranges::count_if(
                            dit->second,
                            [](auto const& p)
                            {
                                return bool(p.first);
                            }
                        )
                    );
                }
                candidates.push_back(
                    {.id          = i + 1,
                     .parameters  = types_.get(c.signature).parameters,
                     .constraints = Status::Valid,
                     .variadic    = false,
                     .deleted     = c.deleted(),
                     .defaults    = dcnt}
                );
            }
        }
        auto selected = overload_with(
            types_,
            candidates,
            exprs,
            [&](Expr e, TypeId to)
            {
                return conversion_sequence(e, to);
            }
        );
        if (selected.status != Status::Valid)
        {
            auto uowner = types_.unqualify(type);
            auto nit    = nominal_scopes_.find(types_.get(uowner).entity);
            if (nit != nominal_scopes_.end())
            {
                if (auto ctit = ast_ctor_templates_.find(nit->second);
                    ctit != ast_ctor_templates_.end())
                {
                    auto cname =
                        reflection_identifier({ReflectKind::Type, uowner});
                    for (auto& ct : ctit->second)
                    {
                        auto saved_trace = last_unwind_trace_;
                        try
                        {
                            auto cargs =
                                deduce_ast_template_args(ct, exprs, {});
                            Tree ctree(*graph_, ct.file, opt_.max_region_nodes);
                            auto entity = graph_->create(
                                ast::NodeKind::FunctionDefinition
                            );
                            raw_publish(
                                entity,
                                st::Field(st::Facet::SyntaxClosed),
                                st::Value::boolean(true)
                            );
                            raw_publish(
                                entity,
                                InstanceOrigin,
                                st::Value::node(ct.syntax)
                            );
                            AnnotationContext ctx{
                                entity,
                                ctree.get(ct.origin).span
                            };
                            ctx.nodes.emplace(ct.syntax, entity);
                            for (auto& p : ct.params)
                            {
                                ctx.parameter_names.insert(p.name);
                            }

                            struct RestoreAnn
                            {
                                Session&           s;
                                AnnotationContext* old;

                                ~RestoreAnn()
                                {
                                    s.annotation_ = old;
                                }
                            } restore_ann{*this, annotation_};

                            annotation_ = &ctx;
                            bool has_pack =
                                !ct.params.empty() && ct.params.back().pack;
                            std::size_t fixed =
                                ct.params.size() - std::size_t(has_pack);
                            auto inner = scopes_.create(ct.file, ct.scope);

                            struct CloseInner
                            {
                                Scopes& s;
                                ScopeId id;

                                ~CloseInner()
                                {
                                    s.close(id);
                                }
                            } close_inner{scopes_, inner};

                            BoundTypes               bound(*this);
                            PackBindings             pack_bindings(*this);
                            bind_enclosing_packs(ct.scope, pack_bindings);
                            TypeTemplateBindings     ttb(*this);
                            VariableTemplateBindings vtb(*this);
                            ConceptBindings          cb(*this);
                            for (std::size_t i = 0; i < fixed; ++i)
                            {
                                bind_ast_template_arg(
                                    inner,
                                    ct.params[i],
                                    cargs[i],
                                    ct.file,
                                    bound,
                                    ttb,
                                    vtb,
                                    cb
                                );
                            }
                            if (has_pack)
                            {
                                auto& p = ct.params.back();
                                auto  dep =
                                    p.kind == templates::ArgKind::Type
                                        ? types_.nominal(
                                              TypeKind::Dependent,
                                              p.syntax
                                          )
                                        : types_.builtin(Builtin::ULongLong);
                                auto psym = scopes_.declare(
                                    inner,
                                    {p.name,
                                     p.kind == templates::ArgKind::Type
                                         ? NameKind::Type
                                         : NameKind::Variable,
                                     dep,
                                     annotation_node(p.syntax),
                                     ct.file,
                                     0}
                                );
                                pack_bindings.add(
                                    psym,
                                    std::span<templates::Argument const>(cargs)
                                        .subspan(fixed)
                                );
                            }
                            if (ct.head_constraint
                                && !satisfies_constraint(
                                    ctree,
                                    ct.head_constraint,
                                    inner
                                ))
                            {
                                continue;
                            }
                            if (ct.tail_constraint
                                && !satisfies_constraint(
                                    ctree,
                                    ct.tail_constraint,
                                    inner
                                ))
                            {
                                continue;
                            }
                            auto src = special_source(
                                ctree,
                                ct.syntax,
                                cname,
                                Access::Public,
                                inner
                            );
                            if (init.copy && !init.list && init.expression
                                && src.explicit_)
                            {
                                continue;
                            }
                            std::size_t prev_cnt = ops.constructors.size();
                            register_special(ctree, src, uowner, inner);
                            if (ops.constructors.size() > prev_cnt)
                            {
                                try
                                {
                                    compile_special(ctree, src, uowner, inner);
                                }
                                catch (...)
                                {
                                    if (ops.constructors.size() > prev_cnt)
                                    {
                                        ops.constructors.resize(prev_cnt);
                                    }
                                    throw;
                                }
                                selected = {
                                    Status::Valid,
                                    Error::None,
                                    ops.constructors.size()
                                };
                                break;
                            }
                        }
                        catch (Failure const&)
                        {
                            last_unwind_trace_ = std::move(saved_trace);
                        }
                    }
                }
            }
        }
        if (selected.status != Status::Valid && !delegating
            && values.size() == 1 && !init.copy && !init.list
            && types_.record(types_.remove_reference(values[0].expr.type)))
        {
            if (auto cf =
                    select_conversion_function(values[0].expr, type, true);
                cf.status == Status::Valid)
            {
                auto conv_val =
                    call_conversion_function(b, values[0], type, true);
                copy_or_move_record(b, id, conv_val, ops, init);
                return vm::invalid;
            }
        }
        if (selected.status != Status::Valid)
        {
            NodeId sp_node =
                arg_items.empty() ? init.expression : arg_items.front().first;
            if (selected.error == Error::Ambiguous
                || selected.error == Error::Type
                || selected.error == Error::NoCandidate)
            {
                auto dc = static_cast<std::uint32_t>(
                    selected.error == Error::Ambiguous
                        ? diagnostics::ErrorCode::OverloadAmbiguousCall
                        : diagnostics::ErrorCode::OverloadNoViableFunction
                );
                fail_diag(
                    selected.error,
                    dc,
                    "no viable constructor for '"
                        + std::string(
                            reflection_identifier({ReflectKind::Type, type})
                        )
                        + "'",
                    to_diag_span(tree, sp_node)
                );
            }
            require(selected.status, selected.error);
        }
        auto& c = ops.constructors.at(selected.candidate - 1);
        if (init.copy && c.explicit_)
        {
            fail(
                Error::Conversion,
                "explicit constructor selected in copy initialization"
            );
        }
        if (c.access != Access::Public && !delegating
            && !member_access_context(
                b,
                types_.unqualify(type),
                c.access,
                b.objects.at(id).is_base_subobject
            ))
        {
            fail(Error::Type, "inaccessible constructor");
        }
        // Value-initialization of a non-user-provided default ctor first zeroes
        // the fields.
        if (c.body == SpecialBody::Defaulted && values.empty())
        {
            if (init.list || init.paren || (init.copy && !init.expression))
            {
                for (auto child : b.objects.at(id).children)
                {
                    initialize_object(tree, child, {}, scope, b, true);
                }
            }
            else if (!delegating && contains(types_.get(type).cv, CV::Const))
            {
                auto* record = types_.record(type);
                if (std::ranges::any_of(
                        record->members,
                        [&](auto& m)
                        {
                            return !default_members_.contains(m.syntax)
                                   && !default_float_members_.contains(m.syntax)
                                   && !default_expr_members_.contains(m.syntax)
                                   && !zero_default_members_.contains(m.syntax);
                        }
                    ))
                {
                    fail(
                        Error::Type,
                        "const object requires const-default-constructible "
                        "class"
                    );
                }
            }
        }
        auto  args   = ctor_addresses(b, id);
        auto& params = types_.get(c.signature).parameters;
        if (values.size() < params.size())
        {
            auto dit = ctor_default_exprs_.find(c.function);
            if (dit == ctor_default_exprs_.end())
            {
                fail(Error::Type, "missing constructor default argument");
            }
            while (values.size() < params.size())
            {
                auto idx             = values.size();
                auto [dnode, dscope] = dit->second.at(idx);
                if (!dnode)
                {
                    fail(Error::Type, "missing constructor default argument");
                }
                SuppressPublish sp_guard(*this);
                Tree            dtree(
                    *graph_,
                    graph_->info(dnode).file,
                    opt_.max_region_nodes
                );
                values.push_back(expression(dtree, dnode, dscope, b));
            }
        }
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            if (init.list && i < arguments.size()
                && types_.arithmetic(params[i]))
            {
                check_narrowing(
                    tree,
                    arguments[i],
                    scope,
                    values[i].expr.type,
                    params[i]
                );
            }
            if (types_.get(params[i]).kind == TypeKind::Record)
            {
                auto cv = conversion_sequence(values[i].expr, params[i]);
                require(cv.status, Error::Conversion);
                auto rid =
                    cv.rank == ConversionRank::UserDefined
                        ? materialize_converting_record(b, values[i], params[i])
                        : record_source(b, values[i], params[i]);
                args.push_back(b.objects.at(rid).address);
            }
            else
            {
                args.push_back(converted(b, values[i], params[i]));
            }
        }
        (void)hidden_call(b, c.function, args);
        return c.function;
    }

    void Session::destroy_projection_impl(
        Builder&      b,
        std::uint32_t id,
        bool          lifetime,
        bool          base_subobject
    )
    {
        Depth guard(*this);
        auto  obj = b.objects.at(id);
        if (types_.get(obj.type).kind == TypeKind::Record)
        {
            auto op = record_operations_.find(types_.get(obj.type).entity);
            if (op != record_operations_.end() && op->second.destructor)
            {
                auto& d = *op->second.destructor;
                if (d.deleted())
                {
                    fail(Error::Deleted, "use of deleted destructor");
                }
                // The derived destructor destroys its own direct and virtual
                // bases. A caller need not have access to their protected
                // destructors. Members and complete objects retain normal checks.
                if (d.access != Access::Public
                    && !(base_subobject && d.access == Access::Protected)
                    && !member_access_context(
                        b, types_.unqualify(obj.type), d.access, false, obj.type
                    ))
                {
                    throw Failure(
                        Error::Type,
                        "inaccessible destructor for " + canonical_type_key(obj.type)
                    );
                }
                if (lifetime)
                {
                    b.emit({.op = vm::Op::DisarmCleanup, .a = obj.address});
                }
                auto args = member_addresses(b, id);
                (void)hidden_call(b, d.function, args);
            }
            auto& def = *types_.record(obj.type);
            if (!def.is_union)
            {
                for (auto i = obj.children.size(); i > 0; --i)
                {
                    auto j = i - 1;
                    if (j < def.bases.size() && def.bases[j].is_virtual)
                    {
                        continue;
                    }
                    destroy_projection_impl(
                        b, obj.children[j], lifetime, j < def.bases.size()
                    );
                }
                for (auto it = obj.virtual_bases.rbegin();
                     it != obj.virtual_bases.rend();
                     ++it)
                {
                    destroy_projection_impl(b, *it, lifetime, true);
                }
            }
        }
        if (lifetime)
        {
            b.emit({.op = vm::Op::EndLifetime, .a = obj.address});
        }
    }

    void Session::destroy_projection(Builder& b, std::uint32_t id)
    {
        // A partial construction unwinds a base directly, without
        // first visiting the derived object's projection.
        destroy_projection_impl(b, id, true, b.objects.at(id).is_base_subobject);
    }

    void Session::destroy_heap_projection(Builder& b, std::uint32_t id)
    {
        destroy_projection_impl(b, id, false);
    }

    bool Session::record_needs_destructor(TypeId type)
    {
        Depth guard(*this);
        type = types_.unqualify(type);
        while (types_.get(type).kind == TypeKind::Array)
        {
            type = types_.get(type).element;
        }
        auto* r = types_.record(type);
        if (!r)
        {
            return false;
        }
        auto op = record_operations_.find(types_.get(type).entity);
        if (op != record_operations_.end() && op->second.destructor)
        {
            return true;
        }
        for (auto& bs : r->bases)
        {
            if (record_needs_destructor(bs.type))
            {
                return true;
            }
        }
        for (auto& m : r->members)
        {
            if (record_needs_destructor(m.type))
            {
                return true;
            }
        }
        return false;
    }

    void Session::local_record(
        Tree&       tree,
        NodeId      syntax,
        Decl const& dec,
        Spec        spec,
        TypeId      type,
        SymbolId    symbol,
        Init        init,
        ScopeId     scope,
        Builder&    b
    )
    {
        if (spec.constinit_)
        {
            fail(
                Error::Unsupported,
                "local constinit record requires static storage"
            );
        }
        (void)ensure_complete_record(type);
        if (abstract_record(type))
        {
            fail(Error::Type, "abstract class object");
        }
        (void)object_layout(types_, type, 4096, true);
        auto id = allocate_object(b, type);
        if (!b.record_locals.emplace(symbol, id).second)
        {
            fail(Error::Conflict, "duplicate local record");
        }
        initialize_object(tree, id, init, scope, b);
        b.object_scopes.back().emplace_back(id, true);
        publish_type(syntax, type);
        publish_type(dec.name_token, type);
        publish(
            dec.name_token,
            st::Field(st::Facet::Binding),
            st::Value::node(annotation_node(syntax))
        );
    }

    void Session::variable(
        Tree&    tree,
        NodeId   syntax,
        Decl     dec,
        Spec     spec,
        NodeId   init,
        ScopeId  scope,
        Builder* body
    )
    {
        if (!dec.name_token)
        {
            fail(Error::Type, "missing variable name");
        }
        auto name = tree.identifier(dec.name_token);
        check_template_shadow(name);
        auto dec_node = tree.direct(syntax, "declarator");
        auto point    = dec_node ? tree.get(dec_node).span.range.end()
                                 : tree.get(dec.name_token).span.range.end();
        auto type     = dec.type;
        bool strict = !body && files_.at(tree.get(syntax).span.file).active_consteval;
        if (strict) spec.constant = true;
        auto check_comptime = [&]()
        {
            if (comptime_type(types_.remove_reference(type))
                && !spec.constant && !(body && body->immediate_context && !spec.static_))
                fail_diag(Error::NonConstant, static_cast<std::uint32_t>(
                              diagnostics::ErrorCode::ConstantEvaluationNotConstantExpression),
                          "__luna_consteval_context object requires constexpr or consteval context",
                          to_diag_span(tree, dec.name_token));
        };
        if (!spec.automatic) check_comptime();
        if (spec.immediate || spec.typedef_ || spec.mutable_)
        {
            fail(Error::Type, "invalid variable specifier");
        }
        if (spec.constinit_ && body && !spec.static_)
        {
            fail(Error::Type, "constinit requires static/thread storage");
        }
        if (spec.automatic)
        {
            if (!init || !type)
            {
                fail(Error::Type, "auto deduction requires initializer");
            }
        }
        else
        {
            if (types_.is_void(type)
                || types_.get(type).kind == TypeKind::Function)
            {
                fail(Error::Type, "invalid object type");
            }
            if (spec.constant)
            {
                type = types_.qualify(type, CV::Const);
            }
        }
        // Flat aggregate arrays use the same appertainment for bound
        // deduction and storage. Leave nested braces and record copies to
        // the regular initializer path.
        auto flat_elements = [&](TypeId element, auto const& vals) -> RecordDefinition const*
        {
            if (body || vals.empty() || types_.get(element).kind != TypeKind::Record)
                return nullptr;
            auto rec = types_.record(element);
            if (!rec || !rec->aggregate || rec->is_union || !rec->bases.empty()
                || rec->members.empty() || rec->traits.default_member_initializer)
                return nullptr;
            for (auto const& m : rec->members)
                if (m.is_bitfield || !types_.arithmetic(m.type)) return nullptr;
            for (auto val : vals)
            {
                auto init = clause_init(tree, val);
                if (init.list || !init.expression) return nullptr;
                auto ts = tree.tokens(init.expression, opt_.max_region_nodes);
                if (ts.size() != 1 || tree.get(ts.front()).token == Token::Identifier)
                    return nullptr;
            }
            return rec;
        };
        if (types_.get(type).kind == TypeKind::Array && !types_.get(type).extent
            && init)
        {
            auto initial = initializer_expression(tree, init);
            auto literal = direct_string(tree, initial.expression);
            if (initial.list)
            {
                auto vals = list_elements(tree, initial.expression);
                if (vals.size() == 1)
                {
                    literal = direct_string(tree, vals.front());
                }
            }
            if (literal)
            {
                auto data = string_data(tree, literal);
                type      = types_.array(
                    types_.get(type).element,
                    data.bytes.size() + 1
                );
            }
            else if (initial.list)
            {
                auto vals = list_elements(tree, initial.expression);
                if (vals.empty())
                {
                    fail(
                        Error::Type,
                        "zero-sized array requires explicit extent"
                    );
                }
                auto element = types_.get(type).element;
                auto rec = flat_elements(element, vals);
                auto count = rec ? 1 + (vals.size() - 1) / rec->members.size() : vals.size();
                type = types_.array(element, count);
            }
        }
        SymbolId symbol{};
        if (dec.qualified_name && !body)
        {
            symbol = unique_syntax(tree, dec.qualified_name, scope);
        }
        else
        {
            if (!body || name != "_")
            {
                for (auto previous : scopes_.existing(scope, name))
                {
                    auto const& old = scopes_.get(previous);
                    if (old.kind != NameKind::Variable
                        || old.declaring_scope != scope
                        || old.file != tree.get(syntax).span.file
                        || old.syntax == syntax)
                    {
                        continue;
                    }
                    auto it = global_var_ids_.find(previous);
                    if (!body && it != global_var_ids_.end() && old.type == type
                        && !spec.static_
                        && !globals_[it->second].internal_linkage)
                    {
                        if (spec.external && !init)
                        {
                            publish_type(syntax, type);
                            publish_type(dec.name_token, type);
                            return;
                        }
                        if (!globals_[it->second].defined)
                        {
                            symbol = previous;
                            break;
                        }
                    }
                    fail(Error::Type, "redefinition of variable");
                }
            }
            if (!symbol)
            {
                symbol = scopes_.declare(
                    scope,
                    {name,
                     NameKind::Variable,
                     type,
                     annotation_node(syntax),
                     tree.get(syntax).span.file,
                     point}
                );
            }
        }
        if (spec.c_linkage)
        {
            c_linkage_symbols_.insert(symbol);
        }
        if (spec.dllimport)
        {
            dllimport_symbols_.insert(symbol);
        }
        if (spec.dllexport)
        {
            dllexport_symbols_.insert(symbol);
        }
        // Evaluate local constexpr projections without first constructing
        // a runtime copy of their compile-time-only source object.
        if (body && body->runtime_body && spec.constant && !spec.static_
            && (!comptime_types_.empty() || !preferred_types_.empty()) && init
            && (spec.automatic || types_.integral(type)))
        {
            auto initial = initializer_expression(tree, init);
            if (initial.expression && !initial.list)
            {
                Builder probe(opt_.lowering);
                probe.immediate_context = true;
                FullExpression full(*this, probe);
                auto value = [&] {
                    SuppressPublish guard(*this);
                    return expression(tree, initial.expression, scope, probe);
                }();
                auto deduced = spec.automatic
                    ? types_.qualify(decay(types_, value.expr.type), CV::Const)
                    : type;
                if (prefer_constant(deduced) && spec.automatic)
                {
                    type = deduced;
                    spec.automatic = false;
                    scopes_.deduced_type(symbol, type);
                }
                else if (types_.integral(deduced)
                    && std::ranges::any_of(probe.objects,
                        [&](auto const& obj) { return prefer_constant(obj.type); }))
                {
                    auto reg = converted(probe, value, deduced);
                    full.finish();
                    auto ev = evaluate(std::move(probe), reg);
                    if (ev.status != Status::Valid) fail(ev.error, ev.message.c_str());
                    auto val = std::get_if<Integer>(&ev.value);
                    if (!val) fail(Error::NonConstant, "expected constant integer");
                    if (spec.automatic) scopes_.deduced_type(symbol, deduced);
                    scopes_.set_constant(symbol, *val);
                    publish_integer(syntax, *val);
                    publish_type(syntax, deduced);
                    publish_type(dec.name_token, deduced);
                    publish(dec.name_token, st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(syntax)));
                    return;
                }
            }
        }
        if (!body || spec.static_ || (spec.constant && !spec.automatic && prefer_constant(type)))
        {
            // Type deduction and evaluation must agree on closure identity.
            std::map<NodeId, TypeId> closures;
            std::optional<ClosureCacheGuard> guard;
            if (!active_closure_cache_)
                guard.emplace(*this, closures);
            if (spec.external && body)
            {
                fail(
                    Error::Unsupported,
                    "block-scope extern declaration not lowered"
                );
            }
            auto initial = initializer_expression(
                tree,
                init,
                types_.get(type).kind == TypeKind::Record
            );
            auto expr = initial.expression;
            if (expr && !initial.list)
            {
                bool is_meta_var = types_.get(type).kind == TypeKind::MetaInfo;
                if (!is_meta_var && spec.automatic)
                {
                    SuppressPublish sp_probe(*this);
                    Builder         pb(opt_.lowering);
                    pb.immediate_context = spec.constant;
                    FullExpression pf(*this, pb);
                    auto           px = expression(tree, expr, scope, pb);
                    pf.finish();
                    if (px.meta_pointee)
                    {
                        if (!spec.constant || spec.decltype_auto || types_.reference(type))
                            fail(Error::NonConstant, "pointer to reflection requires constexpr storage");
                        type = types_.qualify(px.expr.type, merge(spec.cv, CV::Const));
                        scopes_.deduced_type(symbol, type);
                        reflection_pointers_.emplace(symbol, px.meta_pointee);
                        publish_type(syntax, type);
                        publish_type(dec.name_token, type);
                        publish(dec.name_token, st::Field(st::Facet::Binding),
                                st::Value::node(annotation_node(syntax)));
                        return;
                    }
                    if (types_.get(px.expr.type).kind == TypeKind::MetaInfo)
                    {
                        is_meta_var = true;
                    }
                    else if (
                        native_info_span_type_
                        && types_.unqualify(px.expr.type)
                               == native_info_span_type_
                    )
                    {
                        if (px.object != vm::invalid)
                        {
                            if (auto it = pb.meta_seq_objects.find(px.object);
                                it != pb.meta_seq_objects.end())
                            {
                                constexpr_info_spans_[symbol] = it->second;
                            }
                        }
                        if (spec.constant)
                        {
                            type = types_.qualify(
                                native_info_span_type_,
                                CV::Const
                            );
                            scopes_.deduced_type(symbol, type);
                            spec.automatic = false;
                        }
                    }
                }
                else if (
                    native_info_span_type_
                    && types_.unqualify(type) == native_info_span_type_
                )
                {
                    SuppressPublish sp_probe(*this);
                    Builder         pb(opt_.lowering);
                    pb.immediate_context = spec.constant;
                    FullExpression pf(*this, pb);
                    auto           px = expression(tree, expr, scope, pb);
                    pf.finish();
                    if (px.object != vm::invalid)
                    {
                        if (auto it = pb.meta_seq_objects.find(px.object);
                            it != pb.meta_seq_objects.end())
                        {
                            constexpr_info_spans_[symbol] = it->second;
                        }
                    }
                }
                if (is_meta_var)
                {
                    if (contains(spec.cv, CV::Volatile)
                        || contains(types_.get(type).cv, CV::Volatile))
                    {
                        fail(
                            Error::Unsupported,
                            "invalid reflection object type"
                        );
                    }
                    auto r = evaluate_reflection(tree, expr, scope);
                    if (!r.identity_known)
                    {
                        fail(
                            Error::Unsupported,
                            "stored reflection requires complete identity"
                        );
                    }
                    if (spec.automatic)
                    {
                        type = types_.qualify(types_.meta_info(), CV::Const);
                        scopes_.deduced_type(symbol, type);
                    }
                    if (!reflection_constants_.emplace(symbol, r).second)
                    {
                        fail(Error::Conflict, "duplicate reflection constant");
                    }
                    publish_type(syntax, type);
                    publish_type(dec.name_token, type);
                    publish_reflection(syntax, r);
                    publish_reflection(dec.name_token, r);
                    publish(
                        dec.name_token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(syntax))
                    );
                    return;
                }
            }
            auto write_u64 = [&](std::vector<std::uint8_t>& bytes,
                                 std::uint64_t              off,
                                 unsigned                   bytes_count,
                                 std::uint64_t              v)
            {
                for (unsigned bi = 0; bi < bytes_count; ++bi)
                {
                    bytes[std::size_t(off + bi)] = std::uint8_t(v >> (8u * bi));
                }
            };
            auto has_dst_reg = [](vm::Op op) noexcept
            {
                switch (op)
                {
                    case vm::Op::CheckRecord:
                    case vm::Op::Store:
                    case vm::Op::Attach:
                    case vm::Op::OwnVirtualBase:
                    case vm::Op::LinkVirtualBase:
                    case vm::Op::Branch:
                    case vm::Op::Jump:
                    case vm::Op::Return:
                    case vm::Op::ReturnVoid:
                    case vm::Op::Destroy:
                    case vm::Op::DeleteIntegral:
                    case vm::Op::EndLifetime:
                    case vm::Op::Assert:
                    case vm::Op::ArmCleanup:
                    case vm::Op::DisarmCleanup:
                    case vm::Op::MarkLifetime:
                    case vm::Op::Fence:
                    case vm::Op::NonConstant:
                    case vm::Op::Unsupported:
                    case vm::Op::BeginTry:
                    case vm::Op::EndTry:
                    case vm::Op::Throw:
                    case vm::Op::NoexceptBoundary:
                    case vm::Op::FinishReplaceIntegral:
                        return false;
                    default:
                        return true;
                }
            };
            auto trace_reloc =
                [&](std::vector<vm::Instruction> const& code,
                    std::uint32_t r) -> std::optional<GlobalVar::Reloc>
            {
                for (int step = 0; step < 64; ++step)
                {
                    bool found = false;
                    for (std::size_t pi = code.size(); pi > 0; --pi)
                    {
                        auto& ins = code[pi - 1];
                        if (!has_dst_reg(ins.op) || ins.dst != r)
                        {
                            continue;
                        }
                        if (ins.op == vm::Op::Move || ins.op == vm::Op::PtrCast)
                        {
                            r     = ins.a;
                            found = true;
                            break;
                        }
                        if (ins.op == vm::Op::FuncAddr)
                        {
                            return GlobalVar::Reloc{
                                0,
                                vm::invalid,
                                ins.aux,
                                {}
                            };
                        }
                        if (ins.op == vm::Op::GlobalAddr)
                        {
                            return GlobalVar::Reloc{
                                0,
                                std::uint32_t(ins.immediate),
                                vm::invalid,
                                {}
                            };
                        }
                        if (ins.op == vm::Op::StaticString)
                        {
                            std::string s(ins.aux ? ins.aux - 1 : 0, '\0');
                            for (std::size_t si = 0; si + 1 < ins.aux; ++si)
                            {
                                std::uint32_t ch_reg =
                                    ins.a + std::uint32_t(si);
                                for (std::size_t ki = pi - 1; ki > 0; --ki)
                                {
                                    if (has_dst_reg(code[ki - 1].op)
                                        && code[ki - 1].dst == ch_reg
                                        && code[ki - 1].op == vm::Op::Const)
                                    {
                                        s[si] = char(
                                            std::uint8_t(code[ki - 1].immediate)
                                        );
                                        break;
                                    }
                                }
                            }
                            return GlobalVar::Reloc{
                                0,
                                vm::invalid,
                                vm::invalid,
                                std::move(s)
                            };
                        }
                        return std::nullopt;
                    }
                    if (!found)
                    {
                        return std::nullopt;
                    }
                }
                return std::nullopt;
            };
            std::function<void(
                TypeId,
                Init,
                std::uint64_t,
                std::vector<std::uint8_t>&,
                std::vector<GlobalVar::Reloc>&,
                bool
            )>
                fill_static = [&](TypeId                         t,
                                  Init                           in,
                                  std::uint64_t                  off,
                                  std::vector<std::uint8_t>&     bytes,
                                  std::vector<GlobalVar::Reloc>& relocs,
                                  bool                           list_ctx)
            {
                auto& ty = types_.get(t);
                if (ty.kind == TypeKind::Array)
                {
                    if (!in.expression)
                    {
                        return;
                    }
                    auto lit = direct_string(tree, in.expression);
                    if (in.list)
                    {
                        auto vals = list_elements(tree, in.expression);
                        if (vals.size() == 1)
                        {
                            lit = direct_string(tree, vals.front());
                        }
                    }
                    if (lit)
                    {
                        auto text = string_data(tree, lit);
                        if (text.bytes.size() >= ty.extent)
                        {
                            fail(
                                Error::Type,
                                "string initializer exceeds array bound"
                            );
                        }
                        for (std::size_t i = 0; i < text.bytes.size(); ++i)
                        {
                            bytes[std::size_t(off + i)] =
                                std::uint8_t(text.bytes[i]);
                        }
                        return;
                    }
                    if (!in.list)
                    {
                        fail(
                            Error::Unsupported,
                            "static array requires braced initializer"
                        );
                    }
                    auto vals = list_elements(tree, in.expression);
                    if (auto rec = flat_elements(ty.element, vals))
                    {
                        auto width = rec->members.size();
                        if ((vals.size() - 1) / width >= ty.extent)
                            fail(Error::Type, "too many aggregate array initializers");
                        for (std::size_t i = 0; i < vals.size(); ++i)
                        {
                            auto const& m = rec->members[i % width];
                            fill_static(m.type, clause_init(tree, vals[i]),
                                        off + (i / width) * rec->layout.size + m.offset,
                                        bytes, relocs, true);
                        }
                        return;
                    }
                    if (vals.size() > ty.extent)
                    {
                        fail(Error::Type, "too many static array initializers");
                    }
                    auto elem_lay = object_layout(types_, ty.element);
                    for (std::size_t i = 0; i < vals.size(); ++i)
                    {
                        fill_static(
                            ty.element,
                            clause_init(tree, vals[i]),
                            off + i * elem_lay.size,
                            bytes,
                            relocs,
                            true
                        );
                    }
                    return;
                }
                if (auto* rec = types_.record(t))
                {
                    if (rec->is_union)
                    {
                        if (!in.expression)
                        {
                            if (!rec->members.empty())
                            {
                                fill_static(
                                    rec->members[0].type,
                                    {},
                                    off,
                                    bytes,
                                    relocs,
                                    true
                                );
                            }
                            return;
                        }
                        if (!in.list)
                        {
                            if (rec->traits.user_constructor)
                            {
                                return;
                            }
                            fail(
                                Error::Unsupported,
                                "static union requires braced initializer"
                            );
                        }
                        if (auto designated = tree.direct(
                                in.expression,
                                "designated-initializer-list"
                            ))
                        {
                            auto clauses = tree.collect(
                                designated,
                                "designated-initializer-clause",
                                opt_.max_region_nodes
                            );
                            if (clauses.size() != 1)
                            {
                                fail(
                                    Error::Type,
                                    "union designated initializer must specify "
                                    "exactly one member"
                                );
                            }
                            auto dn = tree.direct(clauses[0], "designator"),
                                 vn = tree.direct(
                                     clauses[0],
                                     "brace-or-equal-initializer"
                                 );
                            if (!dn || !vn)
                            {
                                fail(
                                    Error::Conflict,
                                    "designated initializer shape"
                                );
                            }
                            auto tokens = tree.tokens(dn, 3);
                            if (tokens.size() != 2
                                || tree.spelling(tokens[0]) != ".")
                            {
                                fail(Error::Conflict, "invalid designator");
                            }
                            auto mname = tree.identifier(tokens[1]);
                            auto mi    = std::ranges::find_if(
                                rec->members,
                                [&](auto& m)
                                {
                                    return m.name == mname;
                                }
                            );
                            if (mi == rec->members.end())
                            {
                                fail(
                                    Error::Type,
                                    "unknown designated union member"
                                );
                            }
                            fill_static(
                                mi->type,
                                initializer_expression(tree, vn),
                                off,
                                bytes,
                                relocs,
                                true
                            );
                            return;
                        }
                        auto vals = list_elements(tree, in.expression);
                        if (vals.size() > 1)
                        {
                            fail(
                                Error::Type,
                                "too many initializers for union"
                            );
                        }
                        if (!rec->members.empty())
                        {
                            fill_static(
                                rec->members[0].type,
                                vals.empty() ? Init{}
                                             : clause_init(tree, vals[0]),
                                off,
                                bytes,
                                relocs,
                                true
                            );
                        }
                        return;
                    }
                    if (rec->traits.user_constructor && rec->members.empty()
                        && rec->bases.empty())
                    {
                        return;
                    }
                    auto const total_children =
                        rec->bases.size() + rec->members.size();
                    std::vector<Init> explicit_values(total_children);
                    struct StaticDesig
                    {
                        TypeId        type;
                        std::uint64_t byte_off;
                        NodeId        value;
                        std::size_t   top_slot;
                    };
                    std::vector<std::vector<StaticDesig>> nested_desig(
                        total_children
                    );
                    if (in.expression && !in.list)
                    {
                        auto cts = tree.tokens(in.expression, 64);
                        if (cts.size() >= 3
                            && tree.get(cts[cts.size() - 2]).token
                                   == Token::LeftParen
                            && tree.get(cts.back()).token == Token::RightParen
                            && tree.collect(in.expression, "expression-list", 4)
                                   .empty()
                            && tree.collect(
                                       in.expression,
                                       "initializer-list",
                                       4
                            )
                                   .empty())
                        {
                            bool abs =
                                (tree.get(cts[0]).token
                                 == Token::ScopeResolution);
                            std::vector<std::string> qn;
                            bool qok = true, saw_tmpl = false;
                            for (std::size_t qi = abs ? 1 : 0;
                                 qi + 2 < cts.size();
                                 ++qi)
                            {
                                auto tk = tree.get(cts[qi]).token;
                                if (tk == Token::Less)
                                {
                                    saw_tmpl = true;
                                    break;
                                }
                                if (tk == Token::Identifier)
                                {
                                    qn.push_back(tree.identifier(cts[qi]));
                                }
                                else if (tk != Token::ScopeResolution)
                                {
                                    qok = false;
                                    break;
                                }
                            }
                            if (qok && !qn.empty())
                            {
                                auto qr = qualified_lookup(
                                    scope,
                                    qn,
                                    tree.get(cts[0]).span.range.begin,
                                    abs
                                );
                                if (qr.status == Status::Valid
                                    && qr.symbols.size() == 1)
                                {
                                    auto  qsym = qr.symbols.front();
                                    auto& qd   = scopes_.get(qsym);
                                    if ((!saw_tmpl && qd.kind == NameKind::Type
                                         && types_.unqualify(qd.type)
                                                == types_.unqualify(t))
                                        || (saw_tmpl
                                            && qd.kind == NameKind::Template
                                            && !qd.function_template))
                                    {
                                        in.expression = {};
                                    }
                                }
                            }
                        }
                    }
                    if (in.expression)
                    {
                        if (!in.list)
                        {
                            if (rec->members.empty() && rec->bases.empty())
                            {
                                Builder cb(opt_.lowering);
                                cb.immediate_context =
                                    spec.constant || spec.constinit_;
                                FullExpression cf(*this, cb);
                                auto           obj = allocate_object(cb, t);
                                initialize_object(
                                    tree,
                                    obj,
                                    in,
                                    scope,
                                    cb,
                                    in.paren
                                );
                                cf.finish();
                                if (spec.constant || spec.constinit_)
                                {
                                    auto result = cb.integer(Integer::truth(true));
                                    auto ev = evaluate(std::move(cb), result);
                                    if (ev.status != Status::Valid)
                                    {
                                        fail(ev.error, ev.message.c_str());
                                    }
                                }
                                return;
                            }
                            if (rec->traits.user_constructor)
                            {
                                return;
                            }
                            fail(
                                Error::Unsupported,
                                "static record requires braced initializer"
                            );
                        }
                        if (auto designated = tree.direct(
                                in.expression,
                                "designated-initializer-list"
                            ))
                        {
                            struct FlatField
                            {
                                std::string   name;
                                TypeId        type;
                                std::uint64_t byte_off;
                                std::size_t   top_slot;
                                std::size_t   order;
                                std::size_t   union_id;
                                bool          is_direct;
                            };
                            std::vector<FlatField> flat;
                            std::size_t            ord = 0;
                            auto collect_flat = [&](auto&&        self,
                                                    TypeId        cur_t,
                                                    std::uint64_t rel_off,
                                                    std::size_t   top_slot,
                                                    bool top_lvl) -> void
                            {
                                auto* cr = types_.record(cur_t);
                                if (!cr)
                                {
                                    return;
                                }
                                if (cr->is_union)
                                {
                                    auto uid = ord++;
                                    for (auto& um : cr->members)
                                    {
                                        flat.push_back(
                                            {um.name,
                                             um.type,
                                             rel_off,
                                             top_slot,
                                             uid,
                                             uid,
                                             false}
                                        );
                                    }
                                    return;
                                }
                                for (std::size_t bi = 0; bi < cr->bases.size();
                                     ++bi)
                                {
                                    auto& bs = cr->bases[bi];
                                    self(
                                        self,
                                        bs.type,
                                        rel_off + bs.offset,
                                        top_lvl ? bi : top_slot,
                                        false
                                    );
                                }
                                for (std::size_t mi = 0;
                                     mi < cr->members.size();
                                     ++mi)
                                {
                                    auto& mm    = cr->members[mi];
                                    auto  tslot = top_lvl
                                                      ? (cr->bases.size() + mi)
                                                      : top_slot;
                                    if (mm.name.starts_with("__anon_union_"))
                                    {
                                        self(
                                            self,
                                            mm.type,
                                            rel_off + mm.offset,
                                            tslot,
                                            false
                                        );
                                    }
                                    else
                                    {
                                        flat.push_back(
                                            {mm.name,
                                             mm.type,
                                             rel_off + mm.offset,
                                             tslot,
                                             ord++,
                                             std::size_t(-1),
                                             top_lvl}
                                        );
                                    }
                                }
                            };
                            collect_flat(collect_flat, t, 0, 0, true);
                            std::size_t           next = 0;
                            std::set<std::size_t> used_unions;
                            if (auto pre =
                                    tree.direct(designated, "initializer-list"))
                            {
                                auto items = argument_items(
                                    tree,
                                    pre,
                                    "initializer-list",
                                    "initializer-clause"
                                );
                                if (std::ranges::any_of(
                                        items,
                                        [](auto x)
                                        {
                                            return x.second;
                                        }
                                    ))
                                {
                                    fail(
                                        Error::Unsupported,
                                        "initializer pack expansion"
                                    );
                                }
                                if (items.size() > total_children)
                                {
                                    fail(
                                        Error::Unsupported,
                                        "too many record initializers"
                                    );
                                }
                                for (std::size_t i = 0; i < items.size(); ++i)
                                {
                                    explicit_values[i] =
                                        clause_init(tree, items[i].first);
                                }
                                for (auto& ff : flat)
                                {
                                    if (ff.top_slot < items.size())
                                    {
                                        next = std::max(next, ff.order + 1);
                                    }
                                }
                            }
                            for (auto clause : tree.collect(
                                     designated,
                                     "designated-initializer-clause",
                                     opt_.max_region_nodes
                                 ))
                            {
                                auto dn = tree.direct(clause, "designator"),
                                     vn = tree.direct(
                                         clause,
                                         "brace-or-equal-initializer"
                                     );
                                if (!dn || !vn)
                                {
                                    fail(
                                        Error::Conflict,
                                        "designated initializer shape"
                                    );
                                }
                                auto tokens = tree.tokens(dn, 3);
                                if (tokens.size() != 2
                                    || tree.spelling(tokens[0]) != ".")
                                {
                                    fail(Error::Conflict, "invalid designator");
                                }
                                auto mname = tree.identifier(tokens[1]);
                                auto fi    = std::ranges::find_if(
                                    flat,
                                    [&](auto& ff)
                                    {
                                        return ff.name == mname;
                                    }
                                );
                                if (fi == flat.end())
                                {
                                    fail(
                                        Error::Type,
                                        "unknown designated member"
                                    );
                                }
                                if (fi->union_id != std::size_t(-1)
                                    && !used_unions.insert(fi->union_id).second)
                                {
                                    fail(
                                        Error::Type,
                                        "multiple designators for anonymous "
                                        "union"
                                    );
                                }
                                if (fi->order < next)
                                {
                                    fail(
                                        Error::Type,
                                        "designators out of order"
                                    );
                                }
                                next = fi->order + 1;
                                if (fi->is_direct)
                                {
                                    explicit_values[fi->top_slot] =
                                        initializer_expression(tree, vn);
                                }
                                else
                                {
                                    nested_desig[fi->top_slot].push_back(
                                        {fi->type,
                                         fi->byte_off,
                                         vn,
                                         fi->top_slot}
                                    );
                                }
                            }
                        }
                        else
                        {
                            auto vals = list_elements(tree, in.expression);
                            if (vals.size() > total_children)
                            {
                                if (rec->traits.user_constructor)
                                {
                                    return;
                                }
                                fail(
                                    Error::Unsupported,
                                    "too many record initializers"
                                );
                            }
                            for (std::size_t i = 0; i < vals.size(); ++i)
                            {
                                explicit_values[i] = clause_init(tree, vals[i]);
                            }
                        }
                    }
                    for (std::size_t bi = 0; bi < rec->bases.size(); ++bi)
                    {
                        auto& bs = rec->bases[bi];
                        if (!nested_desig[bi].empty())
                        {
                            fill_static(
                                bs.type,
                                {},
                                off + bs.offset,
                                bytes,
                                relocs,
                                true
                            );
                            for (auto& nd : nested_desig[bi])
                            {
                                fill_static(
                                    nd.type,
                                    initializer_expression(tree, nd.value),
                                    off + nd.byte_off,
                                    bytes,
                                    relocs,
                                    true
                                );
                            }
                        }
                        else
                        {
                            fill_static(
                                bs.type,
                                explicit_values[bi],
                                off + bs.offset,
                                bytes,
                                relocs,
                                in.list || list_ctx
                            );
                        }
                    }
                    for (std::size_t i = 0; i < rec->members.size(); ++i)
                    {
                        auto  slot = rec->bases.size() + i;
                        auto& m    = rec->members[i];
                        if (!nested_desig[slot].empty())
                        {
                            for (auto& nd : nested_desig[slot])
                            {
                                fill_static(
                                    nd.type,
                                    initializer_expression(tree, nd.value),
                                    off + nd.byte_off,
                                    bytes,
                                    relocs,
                                    true
                                );
                            }
                        }
                        else if (explicit_values[slot].expression)
                        {
                            fill_static(
                                m.type,
                                explicit_values[slot],
                                off + m.offset,
                                bytes,
                                relocs,
                                in.list || list_ctx
                            );
                        }
                        else if (
                            auto d = default_members_.find(m.syntax);
                            d != default_members_.end()
                        )
                        {
                            auto fmt = types_.representation(m.type);
                            write_u64(
                                bytes,
                                off + m.offset,
                                fmt ? std::max(
                                          1u,
                                          (fmt->format.width + 7u) / 8u
                                      )
                                    : 8u,
                                d->second.bits
                            );
                        }
                        else if (
                            auto fd = default_float_members_.find(m.syntax);
                            fd != default_float_members_.end()
                        )
                        {
                            write_u64(
                                bytes,
                                off + m.offset,
                                fd->second.width == 32 ? 4u : 8u,
                                fd->second.bits
                            );
                        }
                        else if (types_.record(m.type))
                        {
                            fill_static(
                                m.type,
                                {},
                                off + m.offset,
                                bytes,
                                relocs,
                                in.list || list_ctx
                            );
                        }
                    }
                    return;
                }
                NodeId val_expr = in.expression;
                if (in.list)
                {
                    auto vals = list_elements(tree, in.expression);
                    if (vals.size() > 1)
                    {
                        fail(Error::Type, "too many scalar initializers");
                    }
                    if (vals.empty())
                    {
                        return;
                    }
                    val_expr = vals.front();
                }
                if (!val_expr)
                {
                    return;
                }
                if (ty.kind == TypeKind::Pointer || types_.reference(t))
                {
                    if (ty.kind == TypeKind::Pointer)
                    {
                        if (auto lit = direct_string(tree, val_expr))
                        {
                            auto text = string_data(tree, lit);
                            relocs.push_back(
                                {off,
                                 vm::invalid,
                                 vm::invalid,
                                 std::move(text.bytes)}
                            );
                            return;
                        }
                    }
                    Builder cb(opt_.lowering);
                    cb.immediate_context = spec.constant || spec.constinit_;
                    FullExpression cf(*this, cb);
                    auto           x = expression(tree, val_expr, scope, cb);
                    auto cr = types_.reference(t) ? bound_argument(cb, x, t)
                                                  : converted(cb, x, t);
                    cf.finish();
                    if (in.list || list_ctx)
                    {
                        check_narrowing(tree, val_expr, scope, x.expr.type, t);
                    }
                    if ((spec.constant || spec.constinit_)
                        && cb.nonconstant_ptr_regs.contains(cr))
                    {
                        fail(
                            Error::NonConstant,
                            "nonconstant pointer cast in constant initializer"
                        );
                    }
                    if (x.expr.null_constant || is_nullptr(types_, x.expr.type))
                    {
                        return;
                    }
                    if (auto rel = trace_reloc(cb.code, cr))
                    {
                        if (rel->target_func != vm::invalid)
                        {
                            for (auto& [fsym, fid] : function_ids_)
                            {
                                if (fid == rel->target_func
                                    && immediate_functions_.contains(fsym))
                                {
                                    fail(
                                        Error::Type,
                                        "cannot take address of immediate "
                                        "function"
                                    );
                                }
                            }
                        }
                        rel->offset = off;
                        relocs.push_back(std::move(*rel));
                        return;
                    }
                    if (!spec.constant && !spec.constinit_)
                    {
                        std::uint32_t cur_r = cr, int_src = vm::invalid;
                        for (int step = 0; step < 32 && int_src == vm::invalid;
                             ++step)
                        {
                            bool moved = false;
                            for (std::size_t pi = cb.code.size(); pi > 0; --pi)
                            {
                                auto& ins = cb.code[pi - 1];
                                if (!has_dst_reg(ins.op) || ins.dst != cur_r)
                                {
                                    continue;
                                }
                                if (ins.op == vm::Op::Move)
                                {
                                    cur_r = ins.a;
                                    moved = true;
                                    break;
                                }
                                if (ins.op == vm::Op::PtrCast)
                                {
                                    if (ins.aux == 2)
                                    {
                                        int_src = ins.a;
                                        break;
                                    }
                                    cur_r = ins.a;
                                    moved = true;
                                    break;
                                }
                                break;
                            }
                            if (!moved)
                            {
                                break;
                            }
                        }
                        if (int_src != vm::invalid)
                        {
                            Builder ib           = cb;
                            ib.immediate_context = false;
                            auto iev = evaluate(std::move(ib), int_src);
                            if (iev.status == Status::Valid)
                            {
                                if (auto iv = std::get_if<Integer>(&iev.value))
                                {
                                    write_u64(bytes, off, 8u, iv->bits);
                                    return;
                                }
                            }
                        }
                    }
                    cb.immediate_context = true;
                    auto ev              = evaluate(std::move(cb), cr);
                    if (ev.status == Status::Valid)
                    {
                        if (auto p = std::get_if<vm::Pointer>(&ev.value);
                            p && !p->object)
                        {
                            return;
                        }
                    }
                    if ((spec.constant || spec.constinit_)
                        && ev.status != Status::Unsupported)
                        fail(Error::NonConstant, "pointer initializer is not a constant expression");
                    fail(Error::Unsupported, "nonconstant static pointer initializer");
                }
                Builder cb(opt_.lowering);
                cb.immediate_context = true;
                FullExpression cf(*this, cb);
                auto           x = expression(tree, val_expr, scope, cb);
                if (in.list || list_ctx)
                {
                    check_narrowing(tree, val_expr, scope, x.expr.type, t);
                }
                auto cr = converted(cb, x, t);
                cf.finish();
                auto ev = evaluate(std::move(cb), cr);
                if (ev.status != Status::Valid)
                {
                    fail(ev.error, ev.message.c_str());
                }
                if (auto iv = std::get_if<Integer>(&ev.value))
                {
                    auto rfmt = types_.representation(t);
                    write_u64(
                        bytes,
                        off,
                        std::max(
                            1u,
                            ((rfmt ? rfmt->format.width : iv->format.width)
                             + 7u)
                                / 8u
                        ),
                        iv->bits
                    );
                }
                else if (auto fv = std::get_if<Floating>(&ev.value))
                {
                    write_u64(bytes, off, fv->width == 32 ? 4u : 8u, fv->bits);
                }
            };
            if (spec.automatic)
            {
                if (!expr || initial.list)
                {
                    fail(
                        Error::Unsupported,
                        "static auto deduction requires expression"
                    );
                }
                Builder        cb(opt_.lowering);
                FullExpression cf(*this, cb);
                cb.immediate_context = spec.constant;
                auto cx = [&] {
                    SuppressPublish guard(*this);
                    return expression(tree, expr, scope, cb);
                }();
                cf.finish();
                type = types_.qualify(decay(types_, cx.expr.type), spec.cv);
                if (spec.constant)
                {
                    type = types_.qualify(type, CV::Const);
                }
                scopes_.deduced_type(symbol, type);
            }
            check_comptime();
            if ((strict || (spec.constant && prefer_constant(type)))
                && types_.get(type).kind == TypeKind::Record)
            {
                // Check the initializer in the constant VM. Retain the
                // initializer for later evaluations, never a runtime address.
                Builder cb(opt_.lowering);
                cb.immediate_context = true;
                FullExpression full(*this, cb);
                auto object = allocate_object(cb, type);
                initialize_object(tree, object, initial, scope, cb, initial.paren);
                full.finish();
                auto result = cb.integer(Integer::truth(true));
                auto ev = evaluate(std::move(cb), result);
                if (ev.status != Status::Valid)
                    fail(ev.error, ev.message.c_str());
                comptime_initializers_[symbol] = {init, scope};
                publish_type(syntax, type);
                publish_type(dec.name_token, type);
                publish(dec.name_token, st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(syntax)));
                return;
            }
            if (spec.constant && !expr)
            {
                fail(
                    Error::NonConstant,
                    "constexpr variable needs initializer"
                );
            }
            if (!expr && !spec.external
                && contains(types_.get(type).cv, CV::Const)
                && !const_default_constructible(type))
            {
                fail(Error::Type, "uninitialized const object");
            }
            if (types_.reference(type) && !init && !spec.external)
            {
                fail(Error::Type, "reference requires initializer");
            }
            auto storage_type =
                types_.reference(type)
                    ? types_.pointer(types_.remove_reference(type))
                    : type;
            (void)ensure_complete_record(types_.remove_reference(type));
            auto lay        = object_layout(types_, storage_type);
            bool elem_const = false;
            {
                auto et = storage_type;
                while (types_.get(et).kind == TypeKind::Array)
                {
                    et = types_.get(et).element;
                }
                elem_const = contains(types_.get(et).cv, CV::Const);
            }
            GlobalVar gv;
            gv.symbol = symbol;
            gv.name   = name;
            gv.type   = storage_type;
            gv.size   = lay.size;
            gv.align = std::uint32_t(std::max<std::uint64_t>(1, lay.alignment));
            gv.read_only    = spec.constant || elem_const;
            bool unnamed_ns = false;
            for (auto s = scope; s; s = scopes_.parent(s))
            {
                for (auto& [_, un] : unnamed_namespaces_)
                {
                    if (un == s)
                    {
                        unnamed_ns = true;
                    }
                }
            }
            gv.internal_linkage = spec.static_ || unnamed_ns;
            gv.c_linkage        = spec.c_linkage;
            gv.dllimport        = spec.dllimport;
            gv.dllexport        = spec.dllexport;
            gv.defined          = !(spec.external && !init);
            if (gv.defined)
            {
                auto elem = storage_type;
                while (types_.get(elem).kind == TypeKind::Array)
                {
                    elem = types_.get(elem).element;
                }
                if (abstract_record(elem))
                {
                    fail(Error::Type, "abstract class object");
                }
                if (!init && types_.record(elem))
                {
                    auto oit = record_operations_.find(types_.get(elem).entity);
                    if (oit != record_operations_.end())
                    {
                        if (oit->second.destructor
                            && oit->second.destructor->deleted())
                        {
                            fail(Error::Deleted, "use of deleted destructor");
                        }
                        if (!oit->second.constructors.empty())
                        {
                            std::vector<Candidate> cs;
                            for (std::size_t ci = 0;
                                 ci < oit->second.constructors.size();
                                 ++ci)
                            {
                                auto&       c    = oit->second.constructors[ci];
                                std::size_t dcnt = 0;
                                if (auto dit =
                                        ctor_default_exprs_.find(c.function);
                                    dit != ctor_default_exprs_.end())
                                {
                                    dcnt = std::size_t(
                                        std::ranges::count_if(
                                            dit->second,
                                            [](auto const& p)
                                            {
                                                return bool(p.first);
                                            }
                                        )
                                    );
                                }
                                cs.push_back(
                                    {.id = ci + 1,
                                     .parameters =
                                         types_.get(c.signature).parameters,
                                     .constraints = Status::Valid,
                                     .defaults    = dcnt}
                                );
                            }
                            auto sel = overload(types_, cs, {});
                            require(sel.status, sel.error);
                            if (oit->second.constructors.at(sel.candidate - 1)
                                    .deleted())
                            {
                                fail(
                                    Error::Deleted,
                                    "use of deleted default constructor"
                                );
                            }
                        }
                    }
                }
            }
            bool dynamic_local_static = false;
            bool dynamic_ns_global    = false;
            if (gv.defined)
            {
                gv.bytes.assign(std::size_t(lay.size), 0);
                if (body && spec.static_ && !spec.constant)
                {
                    auto* rec = types_.record(type);
                    bool  rec_needs_ctor =
                        rec
                        && (rec->traits.user_constructor
                            || rec->traits.polymorphic || bool(init)
                            || record_has_default(type));
                    if (rec_needs_ctor)
                    {
                        dynamic_local_static = true;
                    }
                    else if (init)
                    {
                        try
                        {
                            fill_static(
                                type,
                                initial,
                                0,
                                gv.bytes,
                                gv.relocs,
                                false
                            );
                        }
                        catch (...)
                        {
                            gv.bytes.assign(std::size_t(lay.size), 0);
                            gv.relocs.clear();
                            dynamic_local_static = true;
                        }
                    }
                }
                else if (
                    !body && !spec.constant && !spec.constinit_
                    && !spec.external
                )
                {
                    auto* rec = types_.record(type);
                    if (rec
                        && ((rec->traits.user_constructor && bool(init))
                            || (!rec->virtual_bases.empty()
                                && (rec->traits.user_constructor || bool(init)
                                    || record_has_default(type)))))
                    {
                        dynamic_ns_global = true;
                    }
                    else if (init)
                    {
                        try
                        {
                            fill_static(
                                type,
                                initial,
                                0,
                                gv.bytes,
                                gv.relocs,
                                false
                            );
                        }
                        catch (Failure const& fl)
                        {
                            if (fl.code() == Error::NonConstant
                                || fl.code() == Error::Unsupported)
                            {
                                gv.bytes.assign(std::size_t(lay.size), 0);
                                gv.relocs.clear();
                                dynamic_ns_global = true;
                            }
                            else
                            {
                                throw;
                            }
                        }
                    }
                }
                else if (init)
                {
                    fill_static(type, initial, 0, gv.bytes, gv.relocs, false);
                }
            }
            if (dynamic_local_static || dynamic_ns_global)
            {
                gv.read_only = false;
            }
            if (!dynamic_local_static && !dynamic_ns_global && expr
                && (spec.constant || spec.constinit_
                    || (types_.integral(type)
                        && contains(types_.get(type).cv, CV::Const)
                        && !contains(types_.get(type).cv, CV::Volatile))))
            {
                if (types_.get(type).kind != TypeKind::Array
                    && types_.get(type).kind != TypeKind::Record)
                {
                    Builder cb(opt_.lowering);
                    cb.immediate_context = spec.constant || spec.constinit_;
                    FullExpression cf(*this, cb);
                    NodeId         val_expr =
                        initial.list
                            ? (
                                  [&]() -> NodeId
                                  {
                                      auto items = list_elements(tree, expr);
                                      return items.empty() ? NodeId{}
                                                           : items.front();
                                  }()
                              )
                            : expr;
                    if (val_expr)
                    {
                        auto cx = expression(tree, val_expr, scope, cb);
                        auto cr = converted(cb, cx, type);
                        cf.finish();
                        auto v = evaluate(std::move(cb), cr);
                        if (v.status == Status::Valid)
                        {
                            if (auto val = std::get_if<Integer>(&v.value))
                            {
                                if (types_.get(type).kind
                                    == TypeKind::MemberPointer)
                                {
                                    if (spec.constant)
                                    {
                                        member_ptr_constants_[symbol] =
                                            val->bits;
                                    }
                                }
                                else
                                {
                                    publish_integer(syntax, *val);
                                    scopes_.set_constant(symbol, *val);
                                }
                            }
                            else if (auto val = std::get_if<Floating>(&v.value))
                            {
                                publish_floating(syntax, *val);
                                if (spec.constant)
                                {
                                    scopes_.set_floating_constant(symbol, *val);
                                }
                            }
                            else if (
                                is_nullptr(types_, type)
                                && std::holds_alternative<vm::Pointer>(v.value)
                                && std::get<vm::Pointer>(v.value)
                                       == vm::Pointer{}
                            )
                            {
                                if (spec.constant)
                                {
                                    nullptr_constants_.insert(symbol);
                                }
                            }
                        }
                        else if (spec.constant || spec.constinit_)
                        {
                            fail(v.error, v.message.c_str());
                        }
                    }
                    else if (spec.constant)
                    {
                        if (auto f = types_.integral(type))
                        {
                            auto z = Integer::make(f->format, 0);
                            publish_integer(syntax, z);
                            scopes_.set_constant(symbol, z);
                        }
                    }
                }
            }
            if (strict || (spec.constant && prefer_constant(type)))
            {
                if (dynamic_ns_global || !spec.constant)
                    fail(Error::NonConstant, "__luna_consteval_context object needs a constant initializer");
                publish_type(syntax, type);
                publish_type(dec.name_token, type);
                publish(dec.name_token, st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(syntax)));
                return;
            }
            auto gid = std::uint32_t(globals_.size());
            if (auto it = global_var_ids_.find(symbol); it != global_var_ids_.end())
            {
                gid = it->second;
                globals_[gid] = std::move(gv);
            }
            else
            {
                globals_.push_back(std::move(gv));
                global_var_ids_.emplace(symbol, gid);
            }
            if (dynamic_ns_global && !body)
            {
                if (functions_.size() >= opt_.max_functions)
                {
                    fail(Error::Budget, "global initializer function budget");
                }
                auto    init_fid = std::uint32_t(functions_.size());
                Builder ib(opt_.lowering);
                ib.object_scopes.emplace_back();
                FullExpression dfull(*this, ib);
                if (types_.record(type))
                {
                    auto vaddr = ib.global_addr(gid);
                    auto obj   = project_object(ib, type, vaddr);
                    initialize_object(tree, obj, initial, scope, ib);
                }
                else if (types_.get(type).kind == TypeKind::Array)
                {
                    auto vaddr              = ib.global_addr(gid);
                    auto obj                = ib.object(type);
                    ib.objects[obj].address = vaddr;
                    initialize_object(tree, obj, initial, scope, ib);
                }
                else if (expr)
                {
                    NodeId val_expr =
                        initial.list
                            ? (
                                  [&]() -> NodeId
                                  {
                                      auto items = list_elements(tree, expr);
                                      return items.empty() ? NodeId{}
                                                           : items.front();
                                  }()
                              )
                            : expr;
                    if (val_expr)
                    {
                        auto x     = expression(tree, val_expr, scope, ib);
                        auto r     = types_.reference(type)
                                         ? bound_argument(ib, x, type)
                                         : converted(ib, x, type);
                        auto vfmt  = types_.representation(storage_type);
                        auto vaddr = ib.global_addr(
                            gid,
                            vfmt ? vfmt->format : IntFormat{}
                        );
                        ib.emit({.op = vm::Op::Store, .a = vaddr, .b = r});
                    }
                }
                dfull.finish();
                cleanup(ib, 0);
                ib.object_scopes.pop_back();
                ib.emit({.op = vm::Op::ReturnVoid});
                functions_.push_back(std::move(ib).finish(false));
                function_returns_[init_fid] = types_.builtin(Builtin::Void);
                function_params_[init_fid]  = {};
                global_init_functions_.push_back(init_fid);
                global_init_gids_.insert(gid);
                ++stats_.functions;
            }
            if (dynamic_local_static && body)
            {
                GlobalVar guard_gv;
                guard_gv.name  = "__guard_" + name + "_" + std::to_string(gid);
                guard_gv.type  = types_.builtin(Builtin::ULongLong);
                guard_gv.size  = 8;
                guard_gv.align = 8;
                guard_gv.read_only        = false;
                guard_gv.internal_linkage = true;
                guard_gv.defined          = true;
                guard_gv.bytes.assign(8, 0);
                auto guard_gid = std::uint32_t(globals_.size());
                globals_.push_back(std::move(guard_gv));
                auto& b = *body;
                auto  gfmt =
                    types_.integral(types_.builtin(Builtin::ULongLong))->format;
                auto gaddr = b.global_addr(guard_gid, gfmt);
                auto gval  = b.reg();
                b.emit({.op = vm::Op::Load, .dst = gval, .a = gaddr});
                auto br        = b.emit({.op = vm::Op::Branch, .a = gval});
                b.code[br].aux = b.pc();
                b.emit(
                    {.op = vm::Op::Store,
                     .a  = gaddr,
                     .b  = b.integer(Integer::make(gfmt, 1))}
                );
                FullExpression dfull(*this, b);
                if (types_.record(type))
                {
                    auto vaddr = b.global_addr(gid);
                    auto obj   = project_object(b, type, vaddr);
                    initialize_object(tree, obj, initial, scope, b);
                }
                else if (expr)
                {
                    NodeId val_expr =
                        initial.list
                            ? (
                                  [&]() -> NodeId
                                  {
                                      auto items = list_elements(tree, expr);
                                      return items.empty() ? NodeId{}
                                                           : items.front();
                                  }()
                              )
                            : expr;
                    if (val_expr)
                    {
                        auto x     = expression(tree, val_expr, scope, b);
                        auto r     = types_.reference(type)
                                         ? bound_argument(b, x, type)
                                         : converted(b, x, type);
                        auto vfmt  = types_.representation(storage_type);
                        auto vaddr = b.global_addr(
                            gid,
                            vfmt ? vfmt->format : IntFormat{}
                        );
                        b.emit({.op = vm::Op::Store, .a = vaddr, .b = r});
                    }
                }
                dfull.finish();
                b.code[br].b = b.pc();
            }
            publish_type(syntax, type);
            publish_type(dec.name_token, type);
            publish(
                dec.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(syntax))
            );
            return;
        }
        Builder local(opt_.lowering);
        local.immediate_context = spec.constant || spec.constinit_;
        auto&          b        = *body;
        FullExpression full(*this, b);
        auto           initial = initializer_expression(
            tree,
            init,
            types_.get(type).kind == TypeKind::Record
        );
        if (types_.get(type).kind == TypeKind::Array && body)
        {
            local_array(
                tree,
                syntax,
                dec,
                spec,
                type,
                symbol,
                initial,
                scope,
                *body
            );
            full.finish();
            return;
        }
        if (types_.get(type).kind == TypeKind::Record && body)
        {
            local_record(
                tree,
                syntax,
                dec,
                spec,
                type,
                symbol,
                initial,
                scope,
                *body
            );
            full.finish();
            return;
        }
        auto                    expr = initial.expression;
        std::optional<EvalExpr> x;
        bool                    zero_init = false;
        if (initial.list)
        {
            if (types_.get(type).kind == TypeKind::Record
                || types_.get(type).kind == TypeKind::Array)
            {
                fail(
                    Error::Unsupported,
                    "aggregate initialization not yet lowered"
                );
            }
            if (spec.automatic)
            {
                fail(
                    Error::Unsupported,
                    "auto list deduction requires initializer_list rules"
                );
            }
            auto items = list_elements(tree, expr);
            if (items.size() > 1)
            {
                fail(Error::Type, "too many scalar initializers");
            }
            if (items.empty())
            {
                if (!types_.arithmetic(type)
                    && types_.get(type).kind != TypeKind::Pointer)
                {
                    fail(Error::Unsupported, "non-scalar list initialization");
                }
                zero_init = true;
                if (types_.arithmetic(type))
                {
                    x = EvalExpr{{type}, zero_value(b, type)};
                }
                else
                {
                    auto r = b.reg();
                    b.emit({.op = vm::Op::Null, .dst = r});
                    x = EvalExpr{{types_.builtin(Builtin::Nullptr)}, r};
                }
            }
            else
            {
                expr = items[0];
                x    = expression(tree, expr, scope, b);
                check_narrowing(tree, expr, scope, x->expr.type, type);
            }
        }
        else if (expr)
        {
            x = expression(tree, expr, scope, b);
        }
        if (x && types_.get(x->expr.type).kind == TypeKind::MetaInfo)
        {
            if ((!spec.automatic && types_.get(type).kind != TypeKind::MetaInfo)
                || contains(spec.cv, CV::Volatile)
                || (!spec.automatic
                    && contains(types_.get(type).cv, CV::Volatile)))
            {
                fail(Error::Unsupported, "invalid reflection object type");
            }
            // A consteval body may manipulate session-owned meta values in
            // ordinary automatic registers. Do not freeze an initializer
            // that depends on a function parameter or a prior assignment.
            if (!spec.constant)
            {
                if (!body || !body->immediate_context)
                {
                    fail(
                        Error::Unsupported,
                        "non-constexpr reflection object requires consteval "
                        "local storage"
                    );
                }
                if (spec.automatic)
                {
                    type = types_.qualify(types_.meta_info(), spec.cv);
                    scopes_.deduced_type(symbol, type);
                }
                auto value = meta_reg(b, *x);
                auto slot  = b.reg();
                b.move(slot, value);
                if (!b.locals.emplace(symbol, slot).second)
                {
                    fail(Error::Conflict, "duplicate local reflection storage");
                }
                full.finish();
                publish_type(syntax, type);
                publish_type(dec.name_token, type);
                publish(
                    dec.name_token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(annotation_node(syntax))
                );
                return;
            }
            auto known = x->reflection;
            if (known && !known->identity_known)
            {
                fail(
                    Error::Unsupported,
                    "stored reflection requires complete identity"
                );
            }
            auto r = known ? *known : evaluate_reflection(tree, expr, scope);
            type   = types_.qualify(types_.meta_info(), CV::Const);
            if (spec.automatic)
            {
                scopes_.deduced_type(symbol, type);
            }
            if (!reflection_constants_.emplace(symbol, r).second)
            {
                fail(Error::Conflict, "duplicate reflection constant");
            }
            full.finish();
            publish_type(syntax, type);
            publish_type(dec.name_token, type);
            publish_reflection(syntax, r);
            publish_reflection(dec.name_token, r);
            publish(
                dec.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(syntax))
            );
            return;
        }
        if (types_.get(type).kind == TypeKind::MetaInfo)
        {
            fail(
                Error::Unsupported,
                "explicit reflection object type requires library integration"
            );
        }
        if (spec.automatic)
        {
            if (spec.decltype_auto)
            {
                if (spec.cv != CV::None || !x
                    || types_.get(type).kind != TypeKind::Dependent)
                {
                    fail(
                        Error::Type,
                        "decltype(auto) requires plain unparenthesized "
                        "initializer"
                    );
                }
                auto core = expr;
                for (std::size_t i = 0; i < opt_.depth; ++i)
                {
                    auto ck = tree.kids(core);
                    if (ck.size() == 1
                        && transparent_expression(tree.get(core).symbol))
                    {
                        core = ck[0];
                        continue;
                    }
                    break;
                }
                auto cs = tree.get(core).symbol;
                if (cs == "id-expression" || cs == "unqualified-id"
                    || (cs == "Token"
                        && tree.get(core).token == Token::Identifier))
                {
                    type = scopes_.get(unique_syntax(tree, core, scope)).type;
                }
                else
                {
                    type = x->expr.category == Category::PRValue
                               ? x->expr.type
                               : types_.ref(
                                     x->expr.type,
                                     x->expr.category == Category::LValue
                                 );
                }
            }
            else
            {
                auto& pt = types_.get(type);
                if (pt.kind == TypeKind::LReference
                    && types_.get(pt.element).kind == TypeKind::Dependent)
                {
                    type = types_.ref(
                        types_.qualify(x->expr.type, types_.get(pt.element).cv),
                        true
                    );
                }
                else if (
                    pt.kind == TypeKind::RReference
                    && types_.get(pt.element).kind == TypeKind::Dependent
                )
                {
                    bool is_lv = (x->expr.category == Category::LValue);
                    type       = types_.ref(
                        types_.qualify(x->expr.type, types_.get(pt.element).cv),
                        is_lv
                    );
                }
                else if (
                    pt.kind == TypeKind::Pointer
                    && types_.get(pt.element).kind == TypeKind::Dependent
                )
                {
                    auto dt = decay(types_, x->expr.type);
                    if (types_.get(dt).kind != TypeKind::Pointer)
                    {
                        fail(Error::Type, "auto* requires pointer initializer");
                    }
                    type = types_.pointer(
                        types_.qualify(
                            types_.get(dt).element,
                            types_.get(pt.element).cv
                        ),
                        pt.cv
                    );
                }
                else
                {
                    type = types_.qualify(decay(types_, x->expr.type), spec.cv);
                    if (spec.constant)
                    {
                        type = types_.qualify(type, CV::Const);
                    }
                }
            }
            check_comptime();
            scopes_.deduced_type(symbol, type);
        }
        if (!types_.reference(type))
        {
            auto& ty = types_.get(type);
            if (ty.kind == TypeKind::Record && body)
            {
                (void)ensure_complete_record(type);
                (void)object_layout(types_, type, 4096, true);
                auto id = allocate_object(b, type);
                if (!b.record_locals.emplace(symbol, id).second)
                {
                    fail(Error::Conflict, "duplicate local record");
                }
                if (x && x->object != vm::invalid
                    && types_.unqualify(x->expr.type) == types_.unqualify(type))
                {
                    if (auto* r = types_.record(type);
                        r && r->traits.user_constructor)
                    {
                        auto oit = record_operations_.find(ty.entity);
                        if (oit != record_operations_.end())
                        {
                            copy_or_move_record(
                                b,
                                id,
                                *x,
                                oit->second,
                                {expr, false, false, true}
                            );
                        }
                        else
                        {
                            copy_initialize_aggregate(b, id, x->object);
                        }
                    }
                    else
                    {
                        copy_initialize_aggregate(b, id, x->object);
                    }
                    arm_destructor(b, id);
                }
                else
                {
                    initialize_object(tree, id, initial, scope, b);
                }
                b.object_scopes.back().emplace_back(id, true);
                full.finish();
                publish_type(syntax, type);
                publish_type(dec.name_token, type);
                publish(
                    dec.name_token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(annotation_node(syntax))
                );
                return;
            }
            if (ty.kind == TypeKind::Record || ty.kind == TypeKind::Array)
            {
                (void)object_layout(types_, type);
                auto element = type;
                while (types_.get(element).kind == TypeKind::Array)
                {
                    element = types_.get(element).element;
                }
                if (auto r = types_.record(element);
                    r && (!r->trivial_default || record_has_default(element))
                    && !expr)
                {
                    fail(
                        Error::Unsupported,
                        "record default initialization requires constructor "
                        "rules"
                    );
                }
                if (body)
                {
                    fail(
                        Error::Unsupported,
                        "local record/array storage needs object lowering"
                    );
                }
            }
        }
        if (types_.reference(type) && !expr)
        {
            fail(Error::Type, "reference requires initializer");
        }
        if (types_.reference(type) && body)
        {
            if (spec.constant || !x || zero_init)
            {
                fail(
                    Error::Unsupported,
                    "constexpr or temporary reference binding"
                );
            }
            auto& ref     = types_.get(type);
            auto  base    = ref.element;
            auto  before  = b.temporaries.size();
            auto  address = bound_argument(b, *x, type);
            if (b.temporaries.size() > before)
            {
                extend_temporary(b, b.temporaries.back());
            }
            else
            {
                extend_temporary(b, x->temporary_root);
            }
            if (types_.record(base))
            {
                auto id = project_object(b, base, address);
                b.record_locals.emplace(symbol, id);
            }
            else
            {
                auto saved = b.reg();
                b.move(saved, address);
                b.reference_locals.emplace(symbol, saved);
            }
            full.finish();
            publish_type(syntax, type);
            publish_type(dec.name_token, type);
            publish(
                dec.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(syntax))
            );
            return;
        }
        if (types_.reference(type)
            || (types_.get(type).kind == TypeKind::Array && expr))
        {
            fail(
                Error::Unsupported,
                "reference/array object initialization requires lifetime "
                "lowering"
            );
        }
        if (spec.constant && !x)
        {
            fail(Error::NonConstant, "constexpr variable needs initializer");
        }
        if (!x && contains(types_.get(type).cv, CV::Const)
            && !const_default_constructible(type))
        {
            fail(Error::Type, "uninitialized const object");
        }
        std::uint32_t reg = vm::invalid;
        if (x)
        {
            reg = converted(b, *x, type);
        }
        if (body)
        {
            if (active_coroutine_)
            {
                spill_coroutine_local(tree.identifier(dec.name_token), type);
            }
            if (types_.arithmetic(type)
                || types_.get(type).kind == TypeKind::Pointer
                || types_.get(type).kind == TypeKind::Enum)
            {
                auto id      = allocate_object(b, type);
                auto address = b.objects[id].address;
                if (x)
                {
                    b.emit(
                        {.op  = vm::Op::Store,
                         .a   = address,
                         .b   = reg,
                         .aux = contains(types_.get(type).cv, CV::Volatile)
                                    ? 1u
                                    : 0u}
                    );
                }
                b.reference_locals.emplace(symbol, address);
                b.object_scopes.back().emplace_back(address);
            }
            else
            {
                auto slot = b.reg();
                if (x)
                {
                    b.move(slot, reg);
                }
                else
                {
                    b.emit({.op = vm::Op::Reset, .dst = slot});
                }
                b.locals.emplace(symbol, slot);
            }
        }
        full.finish();
        bool const_integral = types_.integral(type)
                              && contains(types_.get(type).cv, CV::Const)
                              && !contains(types_.get(type).cv, CV::Volatile);
        if (x && (spec.constant || spec.constinit_ || const_integral))
        {
            vm::Evaluation v;
            if (body)
            {
                auto saved_trace = last_unwind_trace_;
                try
                {
                    SuppressPublish sp_guard(*this);
                    Builder         cb(opt_.lowering);
                    cb.immediate_context = spec.constant || spec.constinit_;
                    cb.object_scopes.emplace_back();
                    FullExpression check(*this, cb);
                    auto cx = zero_init ? EvalExpr{{type}, zero_value(cb, type)}
                                        : expression(tree, expr, scope, cb);
                    if (zero_init && !types_.arithmetic(type))
                    {
                        fail(
                            Error::Unsupported,
                            "non-arithmetic constant value initialization"
                        );
                    }
                    auto cr = converted(cb, cx, type);
                    check.finish();
                    v = evaluate(std::move(cb), cr);
                }
                catch (Failure const&)
                {
                    if (spec.constant || spec.constinit_)
                    {
                        throw;
                    }
                    last_unwind_trace_ = std::move(saved_trace);
                    v.status           = Status::Invalid;
                }
            }
            else
            {
                v = evaluate(std::move(local), reg);
            }
            if (v.status == Status::Valid)
            {
                if (auto val = std::get_if<Integer>(&v.value))
                {
                    if (types_.get(type).kind == TypeKind::MemberPointer)
                    {
                        if (spec.constant)
                        {
                            member_ptr_constants_[symbol] = val->bits;
                        }
                    }
                    else
                    {
                        publish_integer(syntax, *val);
                        if (spec.constant || const_integral)
                        {
                            scopes_.set_constant(symbol, *val);
                        }
                    }
                }
                else if (auto val = std::get_if<Floating>(&v.value))
                {
                    publish_floating(syntax, *val);
                    if (spec.constant)
                    {
                        scopes_.set_floating_constant(symbol, *val);
                    }
                }
                else if (
                    is_nullptr(types_, type)
                    && std::holds_alternative<vm::Pointer>(v.value)
                    && std::get<vm::Pointer>(v.value) == vm::Pointer{}
                )
                {
                    if (spec.constant)
                    {
                        nullptr_constants_.insert(symbol);
                    }
                }
                else if (spec.constant || spec.constinit_)
                {
                    fail(Error::Unsupported, "non-integral constexpr object");
                }
            }
            else if (spec.constant || spec.constinit_)
            {
                fail(v.error, v.message.c_str());
            }
        }
        publish_type(syntax, type);
        publish_type(dec.name_token, type);
        publish(
            dec.name_token,
            st::Field(st::Facet::Binding),
            st::Value::node(annotation_node(syntax))
        );
    }
}  // namespace light::sema
