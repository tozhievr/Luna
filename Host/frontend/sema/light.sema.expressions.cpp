// light::sema::Session - expression analysis, constraints and variable
// templates. Member definitions moved verbatim out of light.sema.cppm by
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

    Session::EvalExpr Session::expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        Depth d(*this);
        n = tree.unwrap_optional(n);
        if (!n)
        {
            fail(Error::Type, "missing expression");
        }
        auto     s = tree.get(n).symbol;
        auto     k = tree.kids(n);
        EvalExpr out;
        if (s == "Token")
        {
            auto token = tree.get(n).token;
            if (token == Token::Identifier)
            {
                out = name_expression(tree, n, scope, b);
            }
            else if (token == Token::KwThis)
            {
                if (b.this_object == vm::invalid)
                {
                    fail(
                        Error::Type,
                        "this requires a nonstatic member context"
                    );
                }
                out = {
                    {types_.pointer(b.objects.at(b.this_object).type)},
                    b.objects.at(b.this_object).address,
                    {},
                    vm::invalid,
                    b.this_object
                };
            }
            else if (token == Token::KwTrue || token == Token::KwFalse)
            {
                auto v = Integer::truth(token == Token::KwTrue);
                out    = {{types_.builtin(Builtin::Bool)}, b.integer(v)};
            }
            else if (token == Token::KwNullptr)
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::Null, .dst = r});
                out = {{types_.builtin(Builtin::Nullptr)}, r};
            }
            else if (
                (token >= Token::IntegerLiteralDecimal
                 && token <= Token::IntegerLiteralHexadecimal)
                || token == Token::IntegerLiteralOctalExplicit
            )
            {
                auto v = integer_literal(
                    types_,
                    tree.text(n),
                    graph_->profile().version
                        == ast::LanguageVersion::Cpp29Draft
                );
                out = {
                    {v.type, Category::PRValue, v.value.bits == 0},
                    b.integer(v.value)
                };
            }
            else if (
                token == Token::UserDefinedIntegerLiteral
                || token == Token::UserDefinedCharacterLiteral
                || token == Token::UserDefinedStringLiteral
                || token == Token::UserDefinedFloatingLiteral
            )
            {
                out = cooked_literal(tree, n, scope, b);
            }
            else if (
                token == Token::FloatingLiteralDecimal
                || token == Token::FloatingLiteralHexadecimal
            )
            {
                out = floating_literal(tree.text(n), b);
            }
            else if (
                token >= Token::CharacterLiteral
                && token <= Token::CharacterLiteralWide
            )
            {
                auto text          = tree.text(n);
                auto profile       = pg::SyntaxLexerProfile(graph_->profile());
                profile.wchar_bits = types_.target().wchar_bits;
                auto lit =
                    lexer::rules_detail::scan_literal(text, profile, true);
                auto value = std::get_if<std::int64_t>(&lit.value);
                if (lit.bad() || lit.length != text.size() || !value)
                {
                    fail(
                        Error::Unsupported,
                        "target-defined or invalid character literal"
                    );
                }
                constexpr Builtin kinds[] = {
                    Builtin::Char,
                    Builtin::Char8,
                    Builtin::Char16,
                    Builtin::Char32,
                    Builtin::WChar
                };
                auto type = types_.builtin(
                    kinds[unsigned(token) - unsigned(Token::CharacterLiteral)]
                );
                out = {
                    {type},
                    b.integer(
                        Integer::make(
                            types_.integral(type)->format,
                            std::uint64_t(*value)
                        )
                    )
                };
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "literal kind needs target-specific lowering"
                );
            }
        }
        else if (s == "string-literal")
        {
            auto data = string_data(tree, n);
            auto elem = types_.qualify(types_.builtin(data.element), CV::Const);
            auto type = types_.array(elem, data.bytes.size() + 1);
            auto address = static_string(b, data.element, data.bytes);
            out          = {{type, Category::LValue}, address};
        }
        else if (s == "id-expression" || s == "unqualified-id")
        {
            auto   pidxs   = tree.collect(n, "pack-index-expression", 2);
            NodeId indexed = (!pidxs.empty()
                              && tree.get(pidxs.front()).span.range
                                     == tree.get(n).span.range)
                                 ? pidxs.front()
                                 : NodeId{};
            if (indexed)
            {
                out = value_pack_index(tree, indexed, scope, b);
            }
            else
            {
                auto ids = tree.collect(
                    n,
                    "simple-template-id",
                    opt_.max_region_nodes
                );
                if (ids.empty())
                {
                    out = name_expression(tree, n, scope, b);
                }
                else
                {
                    NodeId outer_sid = ids.front();
                    for (auto c : ids)
                    {
                        if (tree.get(c).span.range.length
                            > tree.get(outer_sid).span.range.length)
                        {
                            outer_sid = c;
                        }
                    }
                    auto nrange = tree.get(n).span.range;
                    auto srange = tree.get(outer_sid).span.range;
                    if (srange.end() < nrange.end())
                    {
                        // Qualified member after template-id (e.g. `is_same<T,
                        // U>::value`, `is_vector_t<U>::value`)!
                        out = name_expression(tree, n, scope, b);
                    }
                    else
                    {
                        auto id    = outer_sid;
                        auto token = tree.simple_identifier(
                            tree.direct(id, "template-name")
                        );
                        SymbolId              sym{};
                        std::vector<SymbolId> cand_syms;
                        if (srange.begin > nrange.begin)
                        {
                            // Qualified variable-template, concept-id, or
                            // function-template-id
                            auto                     nts = tree.tokens(n, 256);
                            std::vector<std::string> pre;
                            bool                     abs = false;
                            for (auto tk : nts)
                            {
                                if (tree.get(tk).span.range.begin
                                    >= srange.begin)
                                {
                                    break;
                                }
                                if (tree.get(tk).token == Token::ScopeResolution
                                    && pre.empty())
                                {
                                    abs = true;
                                }
                                else if (
                                    tree.get(tk).token == Token::Identifier
                                )
                                {
                                    pre.push_back(tree.identifier(tk));
                                }
                            }
                            pre.push_back(tree.identifier(token));
                            auto fq = qualified_lookup(
                                scope,
                                pre,
                                tree.get(token).span.range.begin,
                                abs
                            );
                            if (fq.status != Status::Valid
                                || fq.symbols.empty())
                            {
                                fail(
                                    Error::Type,
                                    "undeclared qualified concept or template"
                                );
                            }
                            cand_syms = fq.symbols;
                            if (fq.symbols.size() == 1)
                            {
                                sym = fq.symbols.front();
                            }
                        }
                        else
                        {
                            auto lq = lookup(
                                scope,
                                tree.identifier(token),
                                tree.get(token).span.range.begin
                            );
                            if (lq.status == Status::Valid
                                && !lq.symbols.empty())
                            {
                                cand_syms = lq.symbols;
                            }
                            if (cand_syms.size() == 1)
                            {
                                sym = cand_syms.front();
                            }
                            else if (cand_syms.empty())
                            {
                                sym = single_name(tree, token, scope);
                                cand_syms.push_back(sym);
                            }
                        }
                        auto args =
                            explicit_template_arguments(tree, id, scope);
                        if (sym && concepts_.contains(canonical_concept(sym)))
                        {
                            auto result =
                                evaluate_concept(sym, std::move(args));
                            out = {
                                {types_.builtin(Builtin::Bool)},
                                b.integer(Integer::truth(result))
                            };
                        }
                        else if (
                            sym
                            && variable_templates_.contains(
                                canonical_variable_template(sym)
                            )
                        )
                        {
                            auto csym = canonical_variable_template(sym);
                            if (variable_templates_.at(csym).ast_var)
                            {
                                out = instantiate_ast_variable(
                                    csym,
                                    std::move(args),
                                    b
                                );
                            }
                            else
                            {
                                auto [type, value] = evaluate_variable_template(
                                    csym,
                                    std::move(args)
                                );
                                out = {
                                    {type, Category::LValue},
                                    variable_value_reg(b, value)
                                };
                            }
                        }
                        else if (
                            std::ranges::any_of(
                                cand_syms,
                                [&](SymbolId s)
                                {
                                    auto const& d = scopes_.get(s);
                                    return d.kind == NameKind::Template
                                           && d.function_template;
                                }
                            )
                        )
                        {
                            overload_sets_.push_back(
                                {cand_syms, std::move(args), true}
                            );
                            auto ov_id = std::uint32_t(overload_sets_.size());
                            out        = {
                                {types_.builtin(Builtin::Void),
                                 Category::LValue,
                                 false,
                                 ov_id}
                            };
                            sym = cand_syms.front();
                        }
                        else
                        {
                            fail(
                                Error::Unsupported,
                                "template-id value requires concept, "
                                "variable-template, or function-template "
                                "semantics"
                            );
                        }
                        publish(
                            token,
                            st::Field(st::Facet::Binding),
                            st::Value::node(scopes_.get(sym).syntax)
                        );
                    }
                }
            }
        }
        else if (s == "pack-index-expression")
        {
            out = value_pack_index(tree, n, scope, b);
        }
        else if (
            s == "unary-expression" && k.size() == 4
            && tree.get(k[0]).symbol == "type-trait-name"
        )
        {
            auto trait = tree.single_spelling(k[0]);
            auto list  = tree.direct(n, "type-trait-argument-list");
            std::vector<TypeId> eval_types;
            if (list)
            {
                for (auto [arg, expand] : argument_items(
                         tree,
                         list,
                         "type-trait-argument-list",
                         "type-trait-argument"
                     ))
                {
                    auto ty = tree.direct(arg, "type-id");
                    if (!ty)
                    {
                        ty = arg;
                    }
                    if (expand)
                    {
                        auto pack = direct_pack_symbol(tree, ty, scope);
                        if (!pack || !active_packs_.contains(*pack))
                        {
                            fail(
                                Error::Unsupported,
                                "type trait pack expansion requires an active "
                                "type pack"
                            );
                        }
                        for (auto& a : active_packs_.at(*pack))
                        {
                            if (a.kind != templates::ArgKind::Type)
                            {
                                fail(
                                    Error::Type,
                                    "type trait pack argument must denote a "
                                    "type"
                                );
                            }
                            eval_types.push_back(a.type);
                        }
                    }
                    else
                    {
                        eval_types.push_back(type_id(tree, ty, scope));
                    }
                }
            }
            out = {
                {types_.builtin(Builtin::Bool)},
                b.integer(
                    Integer::truth(evaluate_type_trait(trait, eval_types))
                )
            };
        }
        else if (s == "unary-expression" && k.size() == 6
                 && tree.spelling(k[0]) == "__builtin_offsetof")
        {
            auto type = types_.unqualify(type_id(tree, k[2], scope));
            (void)ensure_complete_record(type);
            auto* rec = types_.record(type);
            if (!rec)
                fail(Error::Type, "offsetof requires a complete record");
            auto field = tree.spelling(k[4]);
            auto it = std::ranges::find_if(rec->members, [&](auto const& m)
            {
                return m.name == field;
            });
            if (it == rec->members.end() || it->is_bitfield)
                fail(Error::Type, "offsetof requires a direct, non-bitfield data member");
            auto ty = size_type();
            auto format = types_.integral(ty)->format;
            if (it->offset > mask(format.width))
                fail(Error::Budget, "field offset exceeds target size_t");
            out = {{ty}, b.integer(Integer::make(format, it->offset))};
        }
        else if (
            s == "unary-expression" && k.size() == 6
            && tree.spelling(k[0]) == "__builtin_bit_cast"
        )
        {
            auto to_type = type_id(tree, k[2], scope);
            auto src     = expression(tree, k[4], scope, b);
            auto dst_u   = types_.unqualify(to_type);
            auto src_u   = types_.unqualify(src.expr.type);
            auto bytes   = object_layout(types_, dst_u).size;
            if (bytes != object_layout(types_, src_u).size)
            {
                fail(Error::Type, "__builtin_bit_cast requires equal sizes");
            }
            auto vr = value_reg(b, src);
            auto from_fp = types_.floating(src_u);
            auto to_fp   = types_.floating(dst_u);
            if (from_fp != to_fp)
            {
                auto fp = to_fp ? dst_u : src_u;
                auto integer = types_.integral(to_fp ? src_u : dst_u);
                if (!integer || integer->format.width != float_width(fp)
                    || bytes * 8 != float_width(fp))
                {
                    fail(Error::Unsupported, "unsupported bit cast representation");
                }
                auto r = b.reg();
                b.emit({.op = vm::Op::BitCast, .dst = r, .a = vr,
                        .aux = to_fp ? float_width(fp) : 0u,
                        .format = to_fp ? IntFormat{} : integer->format});
                out = {{dst_u}, r};
            }
            else if (types_.integral(dst_u))
            {
                out = {{dst_u}, b.cast(vr, types_.integral(dst_u)->format)};
            }
            else if (types_.get(dst_u).kind == TypeKind::Pointer)
            {
                out = {{dst_u}, b.ptr_cast(vr, dst_u, 2)};
            }
            else
            {
                out = {{dst_u}, vr};
            }
        }
        else if (
            s == "unary-expression" && k.size() == 6
            && tree.spelling(k[0]) == "__builtin_va_arg"
        )
        {
            auto ap      = expression(tree, k[2], scope, b);
            auto to_type = type_id(tree, k[4], scope);
            auto dst_u   = types_.unqualify(to_type);
            if (ap.address == vm::invalid)
            {
                fail(Error::Type, "__builtin_va_arg requires lvalue va_list");
            }
            auto cur = b.reg();
            b.emit({.op = vm::Op::Load, .dst = cur, .a = ap.address});
            auto next = b.binary(
                vm::Op::Offset,
                cur,
                b.integer(Integer::make({64, false, false}, 8)),
                1
            );
            b.emit({.op = vm::Op::Store, .a = ap.address, .b = next});
            if (types_.get(dst_u).kind == TypeKind::Record)
            {
                (void)ensure_complete_record(dst_u);
                auto ptr_ptr_t = types_.pointer(types_.pointer(dst_u));
                auto slot_ptr  = b.ptr_cast(cur, ptr_ptr_t, 0);
                auto rec_ptr   = b.reg();
                b.emit({.op = vm::Op::Load, .dst = rec_ptr, .a = slot_ptr});
                out = object_expr(
                    b,
                    project_object(b, dst_u, rec_ptr),
                    dst_u,
                    Category::PRValue
                );
            }
            else
            {
                auto slot_ptr = b.ptr_cast(cur, types_.pointer(dst_u), 0);
                auto val      = b.reg();
                auto fmt      = types_.representation(dst_u);
                b.emit(
                    {.op     = vm::Op::Load,
                     .dst    = val,
                     .a      = slot_ptr,
                     .format = fmt ? fmt->format : IntFormat{}}
                );
                out = {{dst_u}, val};
            }
        }
        else if (
            s == "unary-expression" && k.size() == 5
            && tree.spelling(k[0]) == "sizeof" && tree.spelling(k[1]) == "..."
        )
        {
            auto id = single_name(tree, k[3], scope);
            if (!runtime_packs_.contains(id) && !active_packs_.contains(id)
                && !global_packs_.contains(id))
            {
                fail(Error::Type, "sizeof... requires parameter pack");
            }
            auto count  = pack_size(id);
            auto ty     = size_type();
            auto format = types_.integral(ty)->format;
            if (count > mask(format.width))
            {
                fail(Error::Budget, "pack size exceeds target size_t");
            }
            out = {{ty}, b.integer(Integer::make(format, count))};
        }
        else if (s == "reflect-expression")
        {
            auto r         = reflect(tree, n, scope);
            out            = {{types_.meta_info()}};
            out.reflection = r;
        }
        else if (s == "splice-expression")
        {
            if (auto specialization =
                    tree.direct(n, "splice-specialization-specifier"))
            {
                auto part = tree.direct(specialization, "splice-specifier");
                if (!part || k.size() != 2
                    || tree.get(k.front()).token != Token::KwTemplate)
                {
                    fail(
                        Error::Unsupported,
                        "variable template splice expression shape"
                    );
                }
                auto r = splice(tree, part, scope);
                if (r.kind != ReflectKind::Entity || !r.symbol
                    || !variable_templates_.contains(
                        canonical_variable_template(r.symbol)
                    ))
                {
                    fail(
                        Error::Type,
                        "expression specialization splice requires a variable "
                        "template"
                    );
                }
                auto [type, value] = evaluate_variable_template(
                    r.symbol,
                    explicit_template_arguments(tree, specialization, scope)
                );
                out = {{type, Category::LValue}, variable_value_reg(b, value)};
                publish_reflection(specialization, r);
            }
            else
            {
                auto part = tree.direct(n, "splice-specifier");
                if (!part || k.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "template expression splicing not implemented"
                    );
                }
                auto r = splice(tree, part, scope);
                if (r.kind != ReflectKind::Entity || !r.symbol)
                {
                    fail(
                        Error::Type,
                        "expression splice requires a reflected value entity"
                    );
                }
                auto& d = scopes_.get(r.symbol);
                if (d.kind != NameKind::Variable
                    && d.kind != NameKind::Enumerator)
                {
                    fail(
                        Error::Unsupported,
                        "only reflected variables and enumerators are "
                        "expression-spliced"
                    );
                }
                out = symbol_expression(r.symbol, b);
            }
        }
        else if (s == "await-expression")
        {
            if (!active_coroutine_)
            {
                fail(Error::Type, "co_await outside coroutine");
            }
            if (!b.caught.empty())
            {
                fail(
                    Error::Type,
                    "co_await not permitted in exception handler"
                );
            }
            auto operand = tree.direct(n, "cast-expression");
            if (!operand)
            {
                fail(Error::Conflict, "co_await operand missing");
            }
            auto x  = expression(tree, operand, scope, b);
            auto sp = lower_suspend_point(
                b,
                x.expr.type,
                CoroutineSuspendPoint::Kind::Await
            );
            if (types_.is_void(sp.resume_type))
            {
                out = {{sp.resume_type}, vm::invalid};
            }
            else
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::NonConstant});
                out = {{sp.resume_type}, r};
            }
        }
        else if (s == "yield-expression")
        {
            if (!active_coroutine_)
            {
                fail(Error::Type, "co_yield outside coroutine");
            }
            if (!b.caught.empty())
            {
                fail(
                    Error::Type,
                    "co_yield not permitted in exception handler"
                );
            }
            auto& coro = *active_coroutine_;
            if (!coro.has_yield_value)
            {
                fail(
                    Error::Type,
                    "co_yield requires promise_type::yield_value(...)"
                );
            }
            auto operand = tree.direct(n, "assignment-expression");
            if (!operand)
            {
                operand = tree.direct(n, "braced-init-list");
            }
            if (!operand)
            {
                fail(Error::Conflict, "co_yield operand missing");
            }
            auto mit =
                record_methods_.find(types_.get(coro.promise_type).entity);
            Method const* yv = nullptr;
            if (mit != record_methods_.end())
            {
                for (auto& m : mit->second)
                {
                    if (m.name == "yield_value")
                    {
                        yv = &m;
                        break;
                    }
                }
            }
            if (!yv || types_.get(yv->declaration.type).parameters.size() != 1)
            {
                fail(
                    Error::Type,
                    "invalid promise_type::yield_value signature"
                );
            }
            auto x = expression(tree, operand, scope, b);
            (void)converted(
                b,
                x,
                types_.get(yv->declaration.type).parameters.front()
            );
            auto yield_await_t = types_.get(yv->declaration.type).element;
            auto sp            = lower_suspend_point(
                b,
                yield_await_t,
                CoroutineSuspendPoint::Kind::Yield
            );
            if (types_.is_void(sp.resume_type))
            {
                out = {{sp.resume_type}, vm::invalid};
            }
            else
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::NonConstant});
                out = {{sp.resume_type}, r};
            }
        }
        else if (s == "new-expression")
        {
            out = new_integral_expression(tree, n, scope, b);
            if (!b.immediate_context && comptime_type(types_.get(out.expr.type).element))
                fail(Error::NonConstant, "__luna_consteval_context cannot use runtime allocation");
        }
        else if (s == "delete-expression")
        {
            auto operand = tree.direct(n, "cast-expression");
            if (!operand)
            {
                fail(Error::Conflict, "delete operand missing");
            }
            auto x     = expression(tree, operand, scope, b);
            auto t     = types_.get(decay(types_, x.expr.type));
            bool array = false;
            for (auto tok : tree.kids(n))
            {
                if (tree.get(tok).token == Token::LeftBracket)
                {
                    array = true;
                }
            }
            if (t.kind == TypeKind::Pointer && types_.get(t.element).kind == TypeKind::Record
                && !types_.record(t.element))
            {
                (void)ensure_complete_record(t.element);
                if (!types_.record(t.element))
                    fail(Error::Type, "delete requires a complete class at the point of use");
            }
            if (t.kind == TypeKind::Pointer && types_.record(t.element))
            {
                auto elem = types_.unqualify(t.element);
                (void)ensure_complete_record(elem);
                auto oit = record_operations_.find(types_.get(elem).entity);
                if (oit != record_operations_.end() && oit->second.destructor)
                {
                    if (oit->second.destructor->deleted())
                    {
                        fail(Error::Deleted, "use of deleted destructor");
                    }
                    if (oit->second.destructor->access != Access::Public
                        && !member_access_context(
                            b,
                            types_.unqualify(elem),
                            oit->second.destructor->access,
                            false,
                            elem
                        ))
                    {
                        fail(Error::Type, "inaccessible destructor");
                    }
                }
                auto p_reg   = value_reg(b, x);
                auto br      = b.emit({.op = vm::Op::Branch, .a = p_reg});
                b.code[br].b = b.pc();
                if (!array)
                {
                    if (oit != record_operations_.end()
                        && oit->second.destructor
                        && oit->second.destructor->dispatch != vm::invalid)
                    {
                        auto root = b.reg();
                        b.emit(
                            {.op = vm::Op::RecordRoot, .dst = root, .a = p_reg}
                        );
                        (void)hidden_call(
                            b,
                            oit->second.destructor->dispatch,
                            std::span<std::uint32_t const>(&p_reg, 1)
                        );
                        b.emit(
                            {.op        = vm::Op::DeleteIntegral,
                             .a         = root,
                             .aux       = 1u,
                             .immediate = elem.slot}
                        );
                    }
                    else
                    {
                        auto obj_id = project_object(b, elem, p_reg);
                        destroy_heap_projection(b, obj_id);
                        b.emit(
                            {.op        = vm::Op::DeleteIntegral,
                             .a         = p_reg,
                             .aux       = 1u,
                             .immediate = elem.slot}
                        );
                    }
                }
                else if (record_needs_destructor(elem))
                {
                    auto wide = IntFormat{64, false, false};
                    auto esz  = std::max<std::uint64_t>(
                        1,
                        object_layout(types_, elem).size
                    );
                    auto extra = (8 + esz - 1) / esz;
                    auto raw   = b.binary(
                        vm::Op::OffsetBack,
                        p_reg,
                        b.integer(Integer::make(wide, extra)),
                        std::uint32_t(esz)
                    );
                    auto cookie_ptr = b.ptr_cast(
                        raw,
                        types_.pointer(types_.builtin(Builtin::ULongLong)),
                        0
                    );
                    auto count = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = count,
                         .a      = cookie_ptr,
                         .format = wide}
                    );
                    auto zero = b.integer(Integer::make(wide, 0)),
                         one  = b.integer(Integer::make(wide, 1));
                    auto idx  = b.reg();
                    b.move(idx, count);
                    auto start    = b.pc();
                    auto cond     = b.binary(vm::Op::Gt, idx, zero);
                    auto lbr      = b.emit({.op = vm::Op::Branch, .a = cond});
                    b.code[lbr].b = b.pc();
                    b.move(idx, b.binary(vm::Op::Sub, idx, one));
                    auto elem_ptr = b.binary(
                        vm::Op::Offset,
                        p_reg,
                        idx,
                        std::uint32_t(esz)
                    );
                    destroy_heap_projection(
                        b,
                        project_object(b, elem, elem_ptr)
                    );
                    b.emit({.op = vm::Op::Jump, .aux = start});
                    b.code[lbr].aux = b.pc();
                    b.emit(
                        {.op        = vm::Op::DeleteIntegral,
                         .a         = raw,
                         .aux       = 2u,
                         .immediate = elem.slot}
                    );
                }
                else
                {
                    b.emit(
                        {.op        = vm::Op::DeleteIntegral,
                         .a         = p_reg,
                         .aux       = 2u,
                         .immediate = elem.slot}
                    );
                }
                b.code[br].aux = b.pc();
                out            = {{types_.builtin(Builtin::Void)}, vm::invalid};
            }
            else
            {
                if (t.kind != TypeKind::Pointer || !types_.integral(t.element)
                    || types_.get(t.element).kind == TypeKind::Enum)
                {
                    fail(
                        Error::Unsupported,
                        "delete requires integral object pointer"
                    );
                }
                b.emit(
                    {.op        = vm::Op::DeleteIntegral,
                     .a         = value_reg(b, x),
                     .aux       = array ? 2u : 1u,
                     .immediate = types_.unqualify(t.element).slot}
                );
                out = {{types_.builtin(Builtin::Void)}, vm::invalid};
            }
        }
        else if (s == "noexcept-expression")
        {
            auto expr = tree.direct(n, "expression");
            if (!expr)
            {
                fail(Error::Conflict, "noexcept operand missing");
            }
            Builder probe   = b;
            probe.may_throw = false;
            if (probe.object_scopes.empty())
            {
                probe.object_scopes.emplace_back();
            }
            auto           first = probe.pc();
            FullExpression full(*this, probe);
            (void)expression(tree, expr, scope, probe);
            full.finish();
            auto callee_noexcept =
                [&](std::uint32_t fn_idx) -> std::optional<bool>
            {
                for (auto [symbol, index] : function_ids_)
                {
                    if (index == fn_idx)
                    {
                        auto& t = types_.get(scopes_.get(symbol).type);
                        if (t.kind != TypeKind::Function)
                        {
                            fail(Error::Conflict, "noexcept callee type");
                        }
                        return t.noexcept_;
                    }
                }
                for (auto& [ent, methods] : record_methods_)
                {
                    for (auto& m : methods)
                    {
                        if (m.function == fn_idx || m.dispatch == fn_idx)
                        {
                            return types_.get(m.declaration.type).noexcept_;
                        }
                    }
                }
                for (auto& [ent, ops] : record_operations_)
                {
                    for (auto& c : ops.constructors)
                    {
                        if (c.function == fn_idx)
                        {
                            return types_.get(c.signature).noexcept_;
                        }
                    }
                    if (ops.destructor
                        && (ops.destructor->function == fn_idx
                            || ops.destructor->dispatch == fn_idx))
                    {
                        return types_.get(ops.destructor->signature).noexcept_;
                    }
                }
                return std::nullopt;
            };
            bool may_throw = probe.may_throw;
            for (std::size_t i = first; i < probe.code.size(); ++i)
            {
                auto& ins = probe.code[i];
                using O   = vm::Op;
                switch (ins.op)
                {
                    case O::Call:
                    {
                        if (auto nx = callee_noexcept(ins.aux))
                        {
                            may_throw |= !*nx;
                        }
                        else
                        {
                            may_throw = true;
                        }
                        break;
                    }
                    case O::ArmCleanup:
                    {
                        if (auto nx = callee_noexcept(ins.aux))
                        {
                            may_throw |= !*nx;
                        }
                        break;
                    }
                    case O::CallIndirect:
                    {
                        if (ins.immediate)
                        {
                            auto& ft = types_.get(
                                TypeId{std::uint32_t(ins.immediate)}
                            );
                            may_throw |= (ft.kind == TypeKind::Function)
                                             ? !ft.noexcept_
                                             : true;
                        }
                        else
                        {
                            may_throw = true;
                        }
                        break;
                    }
                    case O::Throw:
                    case O::NewIntegral:
                        may_throw = true;
                        break;
                    case O::RecordCast:
                        may_throw |= ins.b != 0;
                        break;
                    case O::Unsupported:
                        fail(
                            Error::Unsupported,
                            "noexcept on unsupported object operation"
                        );
                    default:
                        break;
                }
            }
            out = {
                {types_.builtin(Builtin::Bool)},
                b.integer(Integer::truth(!may_throw))
            };
        }
        else if (s == "fold-expression")
        {
            out = fold_expression(tree, n, scope, b);
        }
        else if (s == "requires-expression")
        {
            auto ok = requires_expression(tree, n, scope);
            out     = {
                {types_.builtin(Builtin::Bool)},
                b.integer(Integer::truth(ok))
            };
        }
        else if (s == "throw-expression")
        {
            if (k.empty() || tree.spelling(k[0]) != "throw")
            {
                fail(Error::Conflict, "throw expression shape");
            }
            std::uint32_t r         = vm::invalid;
            std::uint32_t is_rec    = 0;
            std::uint64_t type_slot = 0;
            if (auto operand = tree.direct(n, "assignment-expression"))
            {
                auto x    = expression(tree, operand, scope, b);
                auto ut   = types_.unqualify(x.expr.type);
                type_slot = ut.slot;
                if (types_.record(ut))
                {
                    is_rec = 1;
                    if (x.object != vm::invalid)
                    {
                        r = b.objects.at(x.object).address;
                    }
                    else if (x.address != vm::invalid)
                    {
                        r = x.address;
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "thrown record requires addressable object"
                        );
                    }
                }
                else if (
                    types_.arithmetic(ut)
                    || types_.get(ut).kind == TypeKind::Pointer
                    || types_.get(ut).kind == TypeKind::Enum
                )
                {
                    r = value_reg(b, x);
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "unsupported exception object type"
                    );
                }
            }
            else
            {
                if (b.caught.empty())
                {
                    fail(Error::Unsupported, "rethrow outside lexical handler");
                }
                auto c = b.caught.back();
                r      = c.value;
                if (c.address != vm::invalid)
                {
                    r = b.reg();
                    b.emit({.op = vm::Op::Load, .dst = r, .a = c.address});
                }
            }
            b.emit(
                {.op        = vm::Op::Throw,
                 .a         = r,
                 .aux       = is_rec,
                 .immediate = type_slot}
            );
            out = {{types_.builtin(Builtin::Void)}, vm::invalid};
        }
        else if (s == "function-call-expression")
        {
            out = call(tree, n, scope, b);
        }
        else if (s == "lambda-expression")
        {
            out = lambda_value(tree, n, scope, b);
        }
        else if (s == "type-conversion-expression")
        {
            out = type_conversion(tree, n, scope, b);
        }
        else if (s == "subscript-expression" && k.size() == 4)
        {
            auto list = tree.direct(n, "expression-list");
            if (!list)
            {
                fail(Error::Unsupported, "empty or multidimensional subscript");
            }
            auto items = argument_items(
                tree,
                tree.direct(list, "initializer-list"),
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
                    "subscript pack expansion requires overload resolution"
                );
            }
            auto base = expression(tree, k[0], scope, b);
            if (has_method(base.expr.type, "operator[]"))
            {
                std::vector<EvalExpr> args;
                for (auto const& item : items)
                    args.push_back(expression(tree, item.first, scope, b));
                out = invoke_method(b, base, method_set(base.expr.type, "operator[]"), args);
                publish_expr(n, out);
                return out;
            }
            if (items.size() != 1)
                fail(Error::Type, "built-in subscript requires one index");
            {
                auto r = value_reg(b, base);
                if (r != vm::invalid)
                {
                    auto copy = b.reg();
                    b.move(copy, r);
                    base.reg     = copy;
                    base.address = vm::invalid;
                }
            }
            auto index = expression(tree, items.front().first, scope, b);
            if (types_.integral(decay(types_, base.expr.type)))
            {
                std::swap(base, index);
            }
            auto  pt = decay(types_, base.expr.type);
            auto& p  = types_.get(pt);
            if (p.kind != TypeKind::Pointer
                || !types_.integral(decay(types_, index.expr.type))
                || types_.is_void(p.element))
            {
                fail(Error::Type, "invalid built-in subscript");
            }
            (void)ensure_complete_record(p.element);
            if (!types_.arithmetic(p.element)
                && types_.get(p.element).kind != TypeKind::Pointer
                && types_.get(p.element).kind != TypeKind::Enum
                && types_.get(p.element).kind != TypeKind::Array
                && !types_.record(p.element))
            {
                fail(
                    Error::Unsupported,
                    "only arithmetic, pointer, enum, array, or record array "
                    "elements lowered"
                );
            }
            auto ptr = b.binary(
                vm::Op::Offset,
                value_reg(b, base),
                arithmetic_cast(
                    b,
                    index,
                    types_.promote(decay(types_, index.expr.type))
                ),
                element_stride(p.element)
            );
            if (types_.record(p.element))
            {
                out = object_expr(
                    b,
                    project_object(b, p.element, ptr),
                    p.element,
                    Category::LValue
                );
            }
            else if (types_.get(p.element).kind == TypeKind::Array)
            {
                out = {{p.element, Category::LValue}, ptr};
            }
            else
            {
                out = {{p.element, Category::LValue}, vm::invalid, {}, ptr};
            }
        }
        else if (
            s == "pm-expression" && k.size() == 3
            && (tree.single_spelling(k[1]) == ".*"
                || tree.single_spelling(k[1]) == "->*")
        )
        {
            // Constant address-of-member identity is consumed directly by the
            // built-in operator, or evaluated from a TypeKind::MemberPointer
            // expression.
            auto                rhs  = k[2];
            auto                core = rhs;
            std::vector<NodeId> wrappers;
            bool                direct_amp = false;
            for (;;)
            {
                auto kind     = tree.get(core).symbol;
                auto children = tree.kids(core);
                if (kind == "unary-expression" && children.size() == 2
                    && tree.single_spelling(children[0]) == "&")
                {
                    direct_amp = true;
                    break;
                }
                if (children.size() == 1 && transparent_expression(kind))
                {
                    wrappers.push_back(core);
                    core = children.front();
                    continue;
                }
                if (kind == "primary-expression" && children.size() == 3
                    && tree.spelling(children.front()) == "("
                    && tree.spelling(children.back()) == ")")
                {
                    wrappers.push_back(core);
                    core = children[1];
                    continue;
                }
                break;
            }
            if (direct_amp)
            {
                auto children = tree.kids(core);
                auto names    = tree.tokens(children[1], 8);
                if (names.size() != 3
                    || tree.get(names[0]).token != Token::Identifier
                    || tree.get(names[1]).token != Token::ScopeResolution
                    || tree.get(names[2]).token != Token::Identifier)
                {
                    fail(
                        Error::Unsupported,
                        "member pointer requires simple class-qualified name"
                    );
                }
                auto  owner_id   = single_name(tree, names[0], scope);
                auto& owner_decl = scopes_.get(owner_id);
                if (owner_decl.kind != NameKind::Type
                    || (!types_.record(owner_decl.type)
                        && !ensure_complete_record(owner_decl.type)))
                {
                    fail(
                        Error::Type,
                        "member pointer owner must be complete class"
                    );
                }
                auto owner  = owner_decl.type;
                auto member = find_member(owner, tree.identifier(names[2]));
                if (!member.member || member.path.size() != 1
                    || !member.accessible
                    || types_.reference(member.member->type)
                    || !types_.arithmetic(member.member->type)
                    || types_.record(owner)->is_union)
                {
                    fail(
                        Error::Unsupported,
                        "member pointer requires direct public arithmetic data "
                        "member"
                    );
                }
                if (member.member->is_bitfield)
                    fail(Error::Type, "cannot form a pointer to a bit-field");
                auto pointer_type =
                    types_.member_pointer(owner, member.member->type);
                publish(
                    names[0],
                    st::Field(st::Facet::Binding),
                    st::Value::node(owner_decl.syntax)
                );
                publish(
                    names[2],
                    st::Field(st::Facet::Binding),
                    st::Value::node(member.member->syntax)
                );
                publish_type(children[1], member.member->type);
                for (auto at : wrappers)
                {
                    publish_type(at, pointer_type);
                    publish(
                        at,
                        ValueCategory,
                        st::Value::u64(unsigned(Category::PRValue))
                    );
                    publish(
                        at,
                        MemberPointerTarget,
                        st::Value::node(member.member->syntax)
                    );
                }
                publish_type(core, pointer_type);
                publish(
                    core,
                    ValueCategory,
                    st::Value::u64(unsigned(Category::PRValue))
                );
                publish(
                    core,
                    MemberPointerTarget,
                    st::Value::node(member.member->syntax)
                );
                auto obj = expression(tree, k[0], scope, b);
                auto op  = tree.single_spelling(k[1]);
                if (op == "->*")
                {
                    auto ptr = types_.get(obj.expr.type);
                    if (ptr.kind == TypeKind::Pointer)
                    {
                        (void)ensure_complete_record(ptr.element);
                    }
                    if (ptr.kind != TypeKind::Pointer
                        || !types_.record(ptr.element))
                    {
                        fail(
                            Error::Type,
                            "arrow-star requires pointer to class"
                        );
                    }
                    obj = object_expr(
                        b,
                        project_object(b, ptr.element, value_reg(b, obj)),
                        ptr.element
                    );
                }
                (void)ensure_complete_record(obj.expr.type);
                if (!types_.record(obj.expr.type) || obj.object == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "member pointer requires addressable class object"
                    );
                }
                auto relation = base_path(types_, obj.expr.type, owner);
                require(relation.status, Error::Type);
                if (!relation.accessible
                    || !types_.record(obj.expr.type)->virtual_bases.empty())
                {
                    fail(
                        Error::Unsupported,
                        "member pointer base conversion requires accessible "
                        "nonvirtual base"
                    );
                }
                auto object  = obj.object;
                auto project = [&](std::size_t index)
                {
                    if (object >= b.objects.size()
                        || index >= b.objects[object].children.size())
                    {
                        fail(
                            Error::Conflict,
                            "invalid member pointer projection"
                        );
                    }
                    object = b.objects[object].children[index];
                };
                for (auto slot : relation.slots)
                {
                    project(slot);
                }
                project(member.path.front());
                auto type = types_.qualify(
                    member.member->type,
                    types_.get(obj.expr.type).cv
                );
                out = object_expr(
                    b,
                    object,
                    type,
                    obj.expr.category == Category::LValue ? Category::LValue
                                                          : Category::XValue
                );
                if (op == ".*")
                {
                    out.temporary_root = obj.temporary_root;
                }
                publish(
                    n,
                    MemberPointerTarget,
                    st::Value::node(member.member->syntax)
                );
            }
            else
            {
                auto obj = expression(tree, k[0], scope, b);
                auto op  = tree.single_spelling(k[1]);
                if (op == "->*")
                {
                    auto ptr = types_.get(obj.expr.type);
                    if (ptr.kind == TypeKind::Pointer)
                    {
                        (void)ensure_complete_record(ptr.element);
                    }
                    if (ptr.kind != TypeKind::Pointer
                        || !types_.record(ptr.element))
                    {
                        fail(
                            Error::Type,
                            "arrow-star requires pointer to class"
                        );
                    }
                    obj = object_expr(
                        b,
                        project_object(b, ptr.element, value_reg(b, obj)),
                        ptr.element
                    );
                }
                (void)ensure_complete_record(obj.expr.type);
                if (!types_.record(obj.expr.type) || obj.object == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "member pointer requires addressable class object"
                    );
                }
                auto mp = expression(tree, k[2], scope, b);
                if (types_.get(mp.expr.type).kind != TypeKind::MemberPointer)
                {
                    fail(
                        Error::Type,
                        "right operand of .* must be member pointer"
                    );
                }
                auto    mp_reg = value_reg(b, mp);
                Builder pb     = b;
                auto    mpev   = evaluate(std::move(pb), mp_reg);
                if (mpev.status == Status::Valid)
                {
                    auto* mpiv = std::get_if<Integer>(&mpev.value);
                    if (!mpiv || mpiv->bits == 0
                        || mpiv->bits > member_ptrs_.size())
                    {
                        fail(
                            Error::NonConstant,
                            "invalid or null member pointer value"
                        );
                    }
                    auto const& mpt = member_ptrs_[std::size_t(mpiv->bits - 1)];
                    auto relation = base_path(types_, obj.expr.type, mpt.owner);
                    require(relation.status, Error::Type);
                    if (!relation.accessible
                        || !types_.record(obj.expr.type)->virtual_bases.empty())
                    {
                        fail(
                            Error::Unsupported,
                            "member pointer base conversion requires "
                            "accessible nonvirtual base"
                        );
                    }
                    auto object  = obj.object;
                    auto project = [&](std::size_t index)
                    {
                        if (object >= b.objects.size()
                            || index >= b.objects[object].children.size())
                        {
                            fail(
                                Error::Conflict,
                                "invalid member pointer projection"
                            );
                        }
                        object = b.objects[object].children[index];
                    };
                    for (auto slot : relation.slots)
                    {
                        project(slot);
                    }
                    for (auto slot : mpt.path)
                    {
                        project(slot);
                    }
                    auto type = types_.qualify(
                        mpt.field_type,
                        types_.get(obj.expr.type).cv
                    );
                    out = object_expr(
                        b,
                        object,
                        type,
                        obj.expr.category == Category::LValue ? Category::LValue
                                                              : Category::XValue
                    );
                    if (op == ".*")
                    {
                        out.temporary_root = obj.temporary_root;
                    }
                    publish(
                        n,
                        MemberPointerTarget,
                        st::Value::node(mpt.syntax)
                    );
                }
                else
                {
                    if (!types_.record(obj.expr.type)->virtual_bases.empty())
                    {
                        fail(
                            Error::Unsupported,
                            "member pointer base conversion requires "
                            "accessible nonvirtual base"
                        );
                    }
                    auto                     mp_t = types_.get(mp.expr.type);
                    std::vector<std::size_t> matching;
                    for (std::size_t idx = 0; idx < member_ptrs_.size(); ++idx)
                    {
                        auto const& cand = member_ptrs_[idx];
                        if (cand.is_method
                            || types_.get(cand.owner).entity != mp_t.entity
                            || types_.unqualify(cand.field_type)
                                   != types_.unqualify(mp_t.element))
                        {
                            continue;
                        }
                        auto rel = base_path(types_, obj.expr.type, cand.owner);
                        if (rel.status == Status::Valid && rel.accessible)
                        {
                            matching.push_back(idx);
                        }
                    }
                    if (matching.empty())
                    {
                        fail(mpev.error, mpev.message.c_str());
                    }
                    auto field_t = types_.qualify(
                        mp_t.element,
                        types_.get(obj.expr.type).cv
                    );
                    auto cat      = obj.expr.category == Category::LValue
                                        ? Category::LValue
                                        : Category::XValue;
                    auto addr_reg = b.reg();
                    std::vector<std::uint32_t> done_jumps;
                    for (auto idx : matching)
                    {
                        auto const& mpt = member_ptrs_[idx];
                        auto rel  = base_path(types_, obj.expr.type, mpt.owner);
                        auto test = b.binary(
                            vm::Op::Eq,
                            mp_reg,
                            b.integer(
                                Integer::make({64, false, false}, idx + 1)
                            )
                        );
                        auto br = b.emit({.op = vm::Op::Branch, .a = test});
                        b.code[br].b = b.pc();
                        auto cur     = b.objects[obj.object].address;
                        for (auto slot : rel.slots)
                        {
                            auto next = b.reg();
                            b.emit(
                                {.op  = vm::Op::Project,
                                 .dst = next,
                                 .a   = cur,
                                 .aux = std::uint32_t(slot)}
                            );
                            cur = next;
                        }
                        for (auto slot : mpt.path)
                        {
                            auto next = b.reg();
                            b.emit(
                                {.op  = vm::Op::Project,
                                 .dst = next,
                                 .a   = cur,
                                 .aux = std::uint32_t(slot)}
                            );
                            cur = next;
                        }
                        b.move(addr_reg, cur);
                        done_jumps.push_back(b.emit({.op = vm::Op::Jump}));
                        b.code[br].aux = b.pc();
                    }
                    b.emit({.op = vm::Op::NonConstant});
                    for (auto j : done_jumps)
                    {
                        b.code[j].aux = b.pc();
                    }
                    (void)ensure_complete_record(field_t);
                    if (types_.record(field_t))
                    {
                        out = object_expr(
                            b,
                            project_object(b, field_t, addr_reg),
                            field_t,
                            cat
                        );
                    }
                    else
                    {
                        out = {
                            {types_.remove_reference(field_t), cat},
                            vm::invalid,
                            {},
                            addr_reg
                        };
                    }
                    if (op == ".*")
                    {
                        out.temporary_root = obj.temporary_root;
                    }
                }
            }
        }
        else if (s == "class-member-access-expression" && k.size() == 3)
        {
            auto obj = expression(tree, k[0], scope, b);
            auto op  = tree.single_spelling(k[1]);
            if (op == "->")
            {
                (void)ensure_complete_record(obj.expr.type);
                for (int hop = 0; hop < 8 && types_.record(obj.expr.type)
                                  && has_method(obj.expr.type, "operator->");
                     ++hop)
                {
                    obj = invoke_method(
                        b,
                        obj,
                        method_set(obj.expr.type, "operator->"),
                        {}
                    );
                    (void)ensure_complete_record(obj.expr.type);
                }
                auto& ptr = types_.get(obj.expr.type);
                if (ptr.kind == TypeKind::Pointer)
                {
                    (void)ensure_complete_record(ptr.element);
                }
                if (ptr.kind != TypeKind::Pointer
                    || !types_.record(ptr.element))
                {
                    fail(
                        Error::Unsupported,
                        "member access requires complete record pointer"
                    );
                }
                if (obj.object != vm::invalid && obj.object == b.this_object)
                {
                    obj = object_expr(b, obj.object, ptr.element);
                }
                else
                {
                    obj = object_expr(
                        b,
                        project_object(b, ptr.element, value_reg(b, obj)),
                        ptr.element
                    );
                }
            }
            else if (op != ".")
            {
                fail(Error::Unsupported, "member access operator");
            }
            (void)ensure_complete_record(obj.expr.type);
            if (!types_.record(obj.expr.type))
            {
                if (requirement_dependent(obj))
                {
                    fail(
                        Error::Substitution,
                        "substituted member access requires complete record"
                    );
                }
                fail(Error::Type, "member access requires complete record");
            }
            if (obj.object == vm::invalid && obj.address != vm::invalid)
            {
                obj = object_expr(
                    b,
                    project_object(b, obj.expr.type, obj.address),
                    obj.expr.type,
                    obj.expr.category
                );
            }
            NodeId       token{};
            MemberLookup member;
            if (tree.get(k[2]).symbol == "splice-expression")
            {
                auto part = tree.direct(k[2], "splice-specifier");
                if (!part || tree.kids(k[2]).size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "member splice specialization not supported"
                    );
                }
                auto reflected = splice(tree, part, scope);
                if (reflected.kind == ReflectKind::Base)
                {
                    auto* brec = types_.record(reflected.type);
                    if (!brec || reflected.sub_index >= brec->bases.size())
                    {
                        fail(Error::Conflict, "invalid base splice");
                    }
                    auto base_t   = brec->bases[reflected.sub_index].type;
                    auto relation = base_path(
                        types_,
                        obj.expr.type,
                        base_t,
                        opt_.max_region_nodes
                    );
                    require(relation.status, Error::Type);
                    if (!relation.accessible)
                    {
                        fail(
                            Error::Unsupported,
                            "base splice requires accessible base"
                        );
                    }
                    auto cur = obj.object;
                    for (auto slot : relation.slots)
                    {
                        if (cur == vm::invalid
                            || slot >= b.objects.at(cur).children.size())
                        {
                            fail(
                                Error::Conflict,
                                "invalid base splice projection"
                            );
                        }
                        cur = b.objects.at(cur).children[slot];
                    }
                    auto qt =
                        types_.qualify(base_t, types_.get(obj.expr.type).cv);
                    auto cat = obj.expr.category == Category::LValue
                                   ? Category::LValue
                                   : Category::XValue;
                    out      = object_expr(b, cur, qt, cat);
                    if (op == ".")
                    {
                        out.temporary_root = obj.temporary_root;
                    }
                    token = k[2];
                    publish_reflection(token, reflected);
                    publish_expr(n, out);
                    return out;
                }
                if (reflected.kind != ReflectKind::Entity || !reflected.symbol)
                {
                    fail(
                        Error::Type,
                        "member splice requires reflected non-static data "
                        "member"
                    );
                }
                auto info = reflected_fields_.find(reflected.symbol);
                if (info == reflected_fields_.end())
                {
                    fail(
                        Error::Type,
                        "member splice requires indexed non-static data member"
                    );
                }
                auto  owner    = info->second.owner;
                auto* record   = types_.record(owner);
                auto* receiver = types_.record(obj.expr.type);
                if (!record || !receiver || record->is_union
                    || receiver->is_union || !receiver->virtual_bases.empty())
                {
                    fail(
                        Error::Unsupported,
                        "member splice requires non-union nonvirtual record "
                        "projection"
                    );
                }
                auto relation = base_path(
                    types_,
                    obj.expr.type,
                    owner,
                    opt_.max_region_nodes
                );
                require(relation.status, Error::Type);
                if (!relation.accessible
                    || info->second.access != Access::Public)
                {
                    fail(
                        Error::Unsupported,
                        "member splice requires public field and accessible "
                        "base"
                    );
                }
                auto& declaration = scopes_.get(reflected.symbol);
                auto  field       = std::ranges::find_if(
                    record->members,
                    [&](RecordMember const& member)
                    {
                        return member.syntax == declaration.syntax;
                    }
                );
                if (field == record->members.end()
                    || field->type != declaration.type)
                {
                    fail(
                        Error::Conflict,
                        "reflected field identity does not match record"
                    );
                }
                member.member = &*field;
                member.path.assign(
                    relation.slots.begin(),
                    relation.slots.end()
                );
                member.path.push_back(
                    record->bases.size()
                    + std::size_t(field - record->members.begin())
                );
                token = k[2];
                publish_reflection(token, reflected);
                publish(
                    n,
                    MemberSpliceTarget,
                    st::Value::node(declaration.syntax)
                );
            }
            else
            {
                auto kts   = tree.tokens(k[2], 64);
                auto sr_it = std::ranges::find_if(
                    kts,
                    [&](auto tk)
                    {
                        return tree.get(tk).token == Token::ScopeResolution;
                    }
                );
                if (sr_it != kts.end()
                    && tree.get(kts.back()).token == Token::Identifier)
                {
                    std::size_t last_sr = 0;
                    for (std::size_t ti = 0; ti < kts.size(); ++ti)
                    {
                        if (tree.get(kts[ti]).token == Token::ScopeResolution)
                        {
                            last_sr = ti;
                        }
                    }
                    std::vector<std::string> qs;
                    bool                     abs = false;
                    for (std::size_t ti = 0; ti < last_sr; ++ti)
                    {
                        if (tree.get(kts[ti]).token == Token::ScopeResolution
                            && qs.empty())
                        {
                            abs = true;
                        }
                        else if (tree.get(kts[ti]).token == Token::Identifier)
                        {
                            qs.push_back(tree.identifier(kts[ti]));
                        }
                    }
                    if (qs.empty())
                    {
                        fail(
                            Error::Unsupported,
                            "unsupported qualified member access"
                        );
                    }
                    auto base_r = qualified_lookup(
                        scope,
                        qs,
                        tree.get(k[2]).span.range.begin,
                        abs
                    );
                    if (base_r.status != Status::Valid
                        || base_r.symbols.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "qualified member access base not found"
                        );
                    }
                    auto& bdecl = scopes_.get(base_r.symbols.front());
                    if (bdecl.kind != NameKind::Type
                        || (!types_.record(bdecl.type)
                            && !ensure_complete_record(bdecl.type)))
                    {
                        fail(
                            Error::Type,
                            "qualified member access requires class base"
                        );
                    }
                    auto base_t = bdecl.type;
                    auto rel    = base_path(
                        types_,
                        obj.expr.type,
                        base_t,
                        opt_.max_region_nodes
                    );
                    require(rel.status, Error::Type);
                    token  = kts.back();
                    member = find_member(base_t, tree.identifier(token));
                    member.path.insert(
                        member.path.begin(),
                        rel.slots.begin(),
                        rel.slots.end()
                    );
                    member.accessible &= rel.accessible;
                }
                else
                {
                    token  = tree.simple_identifier(k[2]);
                    member = find_member(obj.expr.type, tree.identifier(token));
                }
            }
            if (!member.member)
            {
                if (requirement_dependent(obj))
                {
                    fail(
                        Error::Substitution,
                        "substituted record has no such member"
                    );
                }
                fail(Error::Type, "unknown data member");
            }
            if (!member.accessible
                && !(
                    obj.object != vm::invalid
                    && member_access_context(
                        b,
                        obj.expr.type,
                        member.member->access,
                        false,
                        obj.expr.type
                    )
                ))
            {
                if (requirement_dependent(obj))
                {
                    fail(
                        Error::Substitution,
                        "inaccessible substituted member"
                    );
                }
                fail(Error::Type, "inaccessible data member");
            }
            // Mutable removes inherited const but preserves volatile and
            // any qualifiers on the declared field itself.
            auto OwnerCV = types_.get(obj.expr.type).cv;
            if (member.member->is_mutable)
                OwnerCV = CV(unsigned(OwnerCV) & ~unsigned(CV::Const));
            auto t = types_.qualify(member.member->type, OwnerCV);
            auto category =
                types_.reference(t) || obj.expr.category == Category::LValue
                    ? Category::LValue
                    : Category::XValue;
            publish(
                token,
                st::Field(st::Facet::Binding),
                st::Value::node(member.member->syntax)
            );
            if (obj.object == vm::invalid && obj.union_owner != vm::invalid
                && types_.record(obj.expr.type))
            {
                auto ptr = b.reg();
                b.emit(
                    {.op  = vm::Op::Project,
                     .dst = ptr,
                     .a   = obj.union_owner,
                     .aux = obj.union_slot}
                );
                obj.object  = project_object(b, obj.expr.type, ptr);
                obj.address = ptr;
            }
            if (obj.object == vm::invalid)
            {
                out = {{types_.remove_reference(t), category}, b.trap(true)};
            }
            else if (
                auto* urec = types_.record(obj.expr.type);
                urec && urec->is_union && member.path.size() == 1
            )
            {
                auto slot = static_cast<std::uint32_t>(member.path.front());
                auto owner_addr = b.objects[obj.object].address;
                if (slot < b.objects[obj.object].children.size())
                {
                    out = object_expr(
                        b,
                        b.objects[obj.object].children[slot],
                        t,
                        category
                    );
                }
                else
                {
                    out = {
                        {types_.remove_reference(t), category},
                        vm::invalid,
                        {},
                        vm::invalid,
                        vm::invalid,
                        vm::invalid
                    };
                }
                out.union_owner = owner_addr;
                out.union_slot  = slot;
                if (op == "." && !types_.reference(t))
                {
                    out.temporary_root = obj.temporary_root;
                }
            }
            else
            {
                auto          id      = obj.object;
                std::uint32_t u_owner = vm::invalid, u_slot = 0;
                bool          u_leaf = false;
                for (std::size_t pi = 0; pi < member.path.size(); ++pi)
                {
                    auto  index = member.path[pi];
                    auto* cur_r = types_.record(b.objects.at(id).type);
                    if (cur_r && cur_r->is_union)
                    {
                        u_owner = b.objects.at(id).address;
                        u_slot  = std::uint32_t(index);
                        if (index < b.objects.at(id).children.size())
                        {
                            id = b.objects.at(id).children[index];
                        }
                        else
                        {
                            auto mt = types_.qualify(
                                cur_r->members.at(index).type,
                                types_.get(obj.expr.type).cv
                            );
                            if (pi + 1 == member.path.size()
                                && !types_.record(mt))
                            {
                                u_leaf = true;
                                break;
                            }
                            auto ptr = b.reg();
                            b.emit(
                                {.op  = vm::Op::Project,
                                 .dst = ptr,
                                 .a   = u_owner,
                                 .aux = u_slot}
                            );
                            id = project_object(b, mt, ptr);
                        }
                        continue;
                    }
                    if (id >= b.objects.size()
                        || index >= b.objects[id].children.size())
                    {
                        fail(Error::Conflict, "invalid object projection");
                    }
                    id = b.objects[id].children[index];
                }
                if (u_leaf)
                {
                    out = {
                        {types_.remove_reference(t), category},
                        vm::invalid,
                        {},
                        vm::invalid,
                        vm::invalid,
                        vm::invalid
                    };
                    out.union_owner = u_owner;
                    out.union_slot  = u_slot;
                }
                else
                {
                    out = object_expr(b, id, t, category);
                    if (u_owner != vm::invalid && !types_.record(t))
                    {
                        out.union_owner = u_owner;
                        out.union_slot  = u_slot;
                    }
                }
                if (op == "." && !types_.reference(t))
                {
                    out.temporary_root = obj.temporary_root;
                }
            }
        }

        else if (
            s == "primary-expression" && k.size() == 3
            && tree.spelling(k[0]) == "(" && tree.spelling(k[2]) == ")"
        )
        {
            out = expression(tree, k[1], scope, b);
        }
        else if (
            s == "unary-expression"
            && ((k.size() == 4
                 && (tree.spelling(k[0]) == "sizeof"
                     || tree.spelling(k[0]) == "alignof"))
                || (k.size() == 2 && tree.spelling(k[0]) == "sizeof"))
        )
        {
            TypeId operand;
            NodeId layout_type{};
            if (k.size() == 4)
            {
                auto ty = tree.direct(n, "nofun-type-id");
                if (!ty)
                {
                    fail(Error::Unsupported, "unsupported layout operand");
                }
                layout_type = ty;
                operand     = type_id(tree, ty, scope);
            }
            else if (auto literal = direct_string(tree, k[1]))
            {
                auto data = string_data(tree, literal);
                operand   = types_.array(
                    types_.qualify(types_.builtin(data.element), CV::Const),
                    data.bytes.size() + 1
                );
                publish_type(literal, operand);
            }
            else
            {
                Builder unevaluated = b;
                if (unevaluated.object_scopes.empty())
                {
                    unevaluated.object_scopes.emplace_back();
                }
                operand = expression(tree, k[1], scope, unevaluated).expr.type;
            }
            for (auto et = operand; types_.get(et).kind == TypeKind::Array;
                 et      = types_.get(et).element)
            {
                (void)ensure_complete_record(et);
            }
            {
                auto et = operand;
                while (types_.get(et).kind == TypeKind::Array)
                {
                    et = types_.get(et).element;
                }
                (void)ensure_complete_record(et);
            }
            Layout layout;
            try
            {
                layout = object_layout(types_, operand);
            }
            catch (Failure const& e)
            {
                if (e.code() == Error::Type && constraint_depth_
                    && substituted_type_name(tree, layout_type, scope))
                {
                    fail(
                        Error::Substitution,
                        "substituted type has no object layout"
                    );
                }
                throw;
            }
            auto t         = types_.target();
            auto size_type = types_.builtin(
                t.pointer_bits == t.int_bits    ? Builtin::UInt
                : t.pointer_bits == t.long_bits ? Builtin::ULong
                                                : Builtin::ULongLong
            );
            auto f = types_.integral(size_type)->format;
            auto v = tree.spelling(k[0]) == "alignof" ? layout.alignment
                                                      : layout.size;
            out    = {{size_type}, b.integer(Integer::make(f, v))};
        }
        else if (
            s == "postfix-expression" && k.size() == 7
            && tree.get(k[0]).symbol == "cast-keyword"
            && tree.single_spelling(k[0]) == "dynamic_cast"
        )
        {
            auto ty = tree.direct(n, "type-id"),
                 ex = tree.direct(n, "expression");
            if (!ty || !ex)
            {
                fail(Error::Conflict, "dynamic_cast shape");
            }
            auto          dest    = type_id(tree, ty, scope);
            auto          x       = expression(tree, ex, scope, b);
            auto&         dt      = types_.get(dest);
            bool          ref     = types_.reference(dest);
            auto          source  = x.expr.type;
            auto          target  = dt.element;
            std::uint32_t address = vm::invalid;
            if (ref)
            {
                if (dt.kind != TypeKind::LReference
                    || x.expr.category != Category::LValue
                    || x.address == vm::invalid)
                {
                    fail(Error::Unsupported, "dynamic_cast reference category");
                }
                address = x.address;
            }
            else
            {
                auto& st = types_.get(source);
                if (dt.kind != TypeKind::Pointer
                    || st.kind != TypeKind::Pointer)
                {
                    fail(
                        Error::Type,
                        "dynamic_cast requires pointer or reference"
                    );
                }
                source  = st.element;
                address = value_reg(b, x);
            }
            auto* sr = types_.record(source);
            auto* tr = types_.record(target);
            if (!sr || (!tr && !(types_.is_void(target) && !ref))
                || !contains(types_.get(target).cv, types_.get(source).cv))
            {
                fail(
                    Error::Unsupported,
                    "dynamic_cast requires complete record types and preserved "
                    "qualifiers"
                );
            }
            if (types_.is_void(target))
            {
                if (!sr->traits.polymorphic)
                {
                    fail(
                        Error::Type,
                        "dynamic_cast<void*> requires polymorphic source"
                    );
                }
                auto result = b.reg();
                b.move(result, address);
                auto branch      = b.emit({.op = vm::Op::Branch, .a = address});
                b.code[branch].b = b.pc();
                b.emit({.op = vm::Op::RecordRoot, .dst = result, .a = address});
                b.code[branch].aux = b.pc();
                out                = {{types_.unqualify(dest)}, result};
                publish_expr(n, out);
                return out;
            }
            auto          up = base_path(types_, source, target);
            std::uint32_t result;
            if (up.status == Status::Valid)
            {
                if (!up.accessible)
                {
                    fail(Error::Conversion, "inaccessible dynamic_cast base");
                }
                result = adjust_base(b, address, source, target, !ref);
            }
            else
            {
                if (up.status != Status::Invalid)
                {
                    require(up.status, Error::Conversion);
                }
                if (!sr->traits.polymorphic)
                {
                    fail(
                        Error::Type,
                        "dynamic_cast requires polymorphic source"
                    );
                }
                result = b.reg();
                b.emit(
                    {.op        = vm::Op::RecordCast,
                     .dst       = result,
                     .a         = address,
                     .b         = ref ? 1u : 0u,
                     .immediate = types_.unqualify(target).slot}
                );
            }
            if (ref)
            {
                out = object_expr(
                    b,
                    project_object(b, target, result),
                    target,
                    Category::LValue
                );
                out.temporary_root = x.temporary_root;
            }
            else
            {
                out = {{types_.unqualify(dest)}, result};
            }
        }
        else if (
            s == "postfix-expression" && k.size() == 7
            && tree.get(k[0]).symbol == "cast-keyword"
            && tree.single_spelling(k[0]) == "static_cast"
        )
        {
            auto ty = tree.direct(n, "type-id"),
                 ex = tree.direct(n, "expression");
            if (!ty || !ex)
            {
                fail(Error::Conflict, "static_cast shape");
            }
            auto dest = type_id(tree, ty, scope);
            if (types_.record(dest))
            {
                out = eval_type_conversion(
                    tree,
                    dest,
                    Init{ex, false, false, true},
                    scope,
                    b
                );
            }
            else
            {
                auto x    = expression(tree, ex, scope, b);
                auto from = decay(types_, x.expr.type);
                if (types_.is_void(dest))
                {
                    out = {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                else if (types_.record(x.expr.type) && types_.arithmetic(dest))
                {
                    out = {
                        {types_.unqualify(dest)},
                        converted(b, x, dest, true)
                    };
                }
                else if (types_.reference(dest))
                {
                    auto base = types_.get(dest).element;
                    bool related =
                        types_.unqualify(base) == types_.unqualify(x.expr.type)
                        || (types_.record(base) && types_.record(x.expr.type)
                            && (base_path(types_, x.expr.type, base).status
                                    == Status::Valid
                                || base_path(types_, base, x.expr.type).status
                                       == Status::Valid));
                    if (related
                        && !contains(
                            types_.get(base).cv,
                            types_.get(x.expr.type).cv
                        ))
                    {
                        fail(
                            Error::Conversion,
                            "reference cast drops cv qualification"
                        );
                    }
                    if (types_.get(dest).kind == TypeKind::LReference
                        && x.expr.category != Category::LValue
                        && (!contains(types_.get(base).cv, CV::Const)
                            || contains(types_.get(base).cv, CV::Volatile)))
                    {
                        fail(
                            Error::Type,
                            "cannot bind non-const lvalue reference to rvalue"
                        );
                    }
                    auto category =
                        types_.get(dest).kind == TypeKind::RReference
                            ? Category::XValue
                            : Category::LValue;
                    auto addr = x.address;
                    if (addr == vm::invalid && x.object != vm::invalid)
                    {
                        addr = b.objects.at(x.object).address;
                    }
                    if (addr != vm::invalid)
                    {
                        if (types_.unqualify(base)
                            == types_.unqualify(x.expr.type))
                        {
                            out = {
                                {base, category},
                                vm::invalid,
                                {},
                                addr,
                                x.object,
                                x.temporary_root
                            };
                        }
                        else if (
                            types_.record(base) && types_.record(x.expr.type)
                        )
                        {
                            if (base_path(types_, x.expr.type, base).status
                                == Status::Valid)
                            {
                                auto address = adjust_base(
                                    b,
                                    addr,
                                    x.expr.type,
                                    base,
                                    false
                                );
                                out = object_expr(
                                    b,
                                    project_object(b, base, address),
                                    base,
                                    category
                                );
                                out.temporary_root = x.temporary_root;
                            }
                            else if (
                                auto down =
                                    base_path(types_, base, x.expr.type);
                                down.status == Status::Valid && down.accessible
                            )
                            {
                                auto daddr =
                                    b.ptr_cast(addr, types_.pointer(base), 0);
                                out = object_expr(
                                    b,
                                    project_object(b, base, daddr),
                                    base,
                                    category
                                );
                                out.temporary_root = x.temporary_root;
                            }
                            else
                            {
                                auto temp_addr = bound_argument(b, x, dest);
                                out            = object_expr(
                                    b,
                                    project_object(b, base, temp_addr),
                                    base,
                                    category
                                );
                            }
                        }
                        else
                        {
                            auto temp_addr = bound_argument(b, x, dest);
                            out            = {
                                {base, category},
                                vm::invalid,
                                {},
                                temp_addr,
                                vm::invalid,
                                x.temporary_root
                            };
                        }
                    }
                    else if (types_.record(base))
                    {
                        auto temp_addr = bound_argument(b, x, dest);
                        out            = object_expr(
                            b,
                            project_object(b, base, temp_addr),
                            base,
                            category
                        );
                    }
                    else if (
                        types_.unqualify(base) == types_.unqualify(x.expr.type)
                    )
                    {
                        auto id = temporary_object(b, base);
                        initialize_leaf(b, id, x);
                        b.temporaries.push_back(id);
                        out = {
                            {base, category},
                            vm::invalid,
                            {},
                            b.objects.at(id).address,
                            vm::invalid,
                            x.temporary_root
                        };
                    }
                    else
                    {
                        auto temp_addr = bound_argument(b, x, dest);
                        out            = {
                            {base, category},
                            vm::invalid,
                            {},
                            temp_addr,
                            vm::invalid,
                            x.temporary_root
                        };
                    }
                }
                else if (
                    types_.get(dest).kind == TypeKind::Pointer
                    && (types_.get(from).kind == TypeKind::Pointer
                        || x.expr.null_constant || is_nullptr(types_, from))
                )
                {
                    if (x.expr.null_constant || is_nullptr(types_, from))
                    {
                        auto r = b.reg();
                        b.emit({.op = vm::Op::Null, .dst = r});
                        out = {{types_.unqualify(dest)}, r};
                    }
                    else if (
                        convert(types_, x.expr, dest).status == Status::Valid
                    )
                    {
                        out = {{types_.unqualify(dest)}, converted(b, x, dest)};
                    }
                    else if (types_.is_void(types_.get(from).element))
                    {
                        out = {
                            {types_.unqualify(dest)},
                            b.ptr_cast(
                                value_reg(b, x),
                                types_.unqualify(types_.get(dest).element),
                                4
                            )
                        };
                    }
                    else if (
                        types_.record(types_.get(from).element)
                        && types_.record(types_.get(dest).element)
                    )
                    {
                        auto sr   = types_.get(from).element,
                             dr   = types_.get(dest).element;
                        auto down = base_path(types_, dr, sr);
                        if (down.status == Status::Valid && down.accessible)
                        {
                            out = {
                                {types_.unqualify(dest)},
                                b.ptr_cast(
                                    value_reg(b, x),
                                    types_.unqualify(dest),
                                    0
                                )
                            };
                        }
                        else
                        {
                            fail(
                                Error::Type,
                                "unsupported static_cast between unrelated "
                                "records"
                            );
                        }
                    }
                    else
                    {
                        fail(Error::Type, "unsupported pointer static_cast");
                    }
                }
                else
                {
                    if ((types_.arithmetic(dest)
                         && types_.arithmetic(x.expr.type))
                        || (types_.get(dest).kind == TypeKind::Pointer
                            && convert(types_, x.expr, dest).status
                                   == Status::Valid)
                        || (types_.get(dest).builtin == Builtin::Bool
                            && convert(types_, x.expr, dest).status
                                   == Status::Valid))
                    {
                        out = {{types_.unqualify(dest)}, converted(b, x, dest)};
                    }
                    else if (
                        types_.get(dest).kind == TypeKind::Enum
                        && (types_.arithmetic(from)
                            || types_.get(from).kind == TypeKind::Enum)
                    )
                    {
                        out = {
                            {types_.unqualify(dest)},
                            b.cast(
                                value_reg(b, x),
                                types_.representation(dest)->format
                            )
                        };
                    }
                    else if (
                        types_.floating(dest) && types_.unscoped_enum(from)
                    )
                    {
                        out = {
                            {types_.unqualify(dest)},
                            b.float_cast(value_reg(b, x), float_width(dest))
                        };
                    }
                    else
                    {
                        if (!types_.integral(dest)
                            || !types_.representation(x.expr.type))
                        {
                            fail(Error::Type, "unsupported static_cast");
                        }
                        out = {
                            {types_.unqualify(dest)},
                            b.cast(
                                value_reg(b, x),
                                types_.integral(dest)->format
                            )
                        };
                    }
                }
            }
        }
        else if (
            s == "postfix-expression" && k.size() == 7
            && tree.get(k[0]).symbol == "cast-keyword"
            && tree.single_spelling(k[0]) == "reinterpret_cast"
        )
        {
            auto ty = tree.direct(n, "type-id"),
                 ex = tree.direct(n, "expression");
            if (!ty || !ex)
            {
                fail(Error::Conflict, "reinterpret_cast shape");
            }
            if (b.immediate_context)
            {
                fail(
                    Error::NonConstant,
                    "reinterpret_cast is not allowed in constant expressions"
                );
            }
            auto  dest = type_id(tree, ty, scope);
            auto  x    = expression(tree, ex, scope, b);
            auto  from = decay(types_, x.expr.type);
            auto& dt   = types_.get(dest);
            auto& ft   = types_.get(from);
            if (dt.kind == TypeKind::Pointer && ft.kind == TypeKind::Pointer)
            {
                out = {
                    {types_.unqualify(dest)},
                    b.ptr_cast(value_reg(b, x), types_.unqualify(dest), 0)
                };
                b.nonconstant_ptr_regs.insert(out.reg);
            }
            else if (dt.kind == TypeKind::Pointer && types_.integral(from))
            {
                out = {
                    {types_.unqualify(dest)},
                    b.ptr_cast(value_reg(b, x), types_.unqualify(dest), 2)
                };
                b.nonconstant_ptr_regs.insert(out.reg);
            }
            else if (
                types_.integral(dest) && !types_.integral(dest)->format.boolean
                && ft.kind == TypeKind::Pointer
            )
            {
                out = {
                    {types_.unqualify(dest)},
                    b.ptr_cast(
                        value_reg(b, x),
                        types_.unqualify(dest),
                        3,
                        types_.integral(dest)->format
                    )
                };
            }
            else if (types_.reference(dest) && x.address != vm::invalid)
            {
                auto base = types_.get(dest).element;
                auto cat  = dt.kind == TypeKind::RReference ? Category::XValue
                                                            : Category::LValue;
                (void)ensure_complete_record(base);
                if (types_.record(base))
                {
                    out = object_expr(
                        b,
                        project_object(b, base, x.address),
                        base,
                        cat
                    );
                }
                else
                {
                    out = {
                        {base, cat},
                        vm::invalid,
                        {},
                        b.ptr_cast(x.address, types_.pointer(base), 0)
                    };
                }
            }
            else
            {
                fail(Error::Unsupported, "unsupported reinterpret_cast");
            }
        }
        else if (
            s == "postfix-expression" && k.size() == 7
            && tree.get(k[0]).symbol == "cast-keyword"
            && tree.single_spelling(k[0]) == "const_cast"
        )
        {
            auto ty = tree.direct(n, "type-id"),
                 ex = tree.direct(n, "expression");
            if (!ty || !ex)
            {
                fail(Error::Conflict, "const_cast shape");
            }
            auto dest = type_id(tree, ty, scope);
            auto x    = expression(tree, ex, scope, b);
            auto from = decay(types_, x.expr.type);
            if (types_.get(dest).kind == TypeKind::Pointer
                && types_.get(from).kind == TypeKind::Pointer)
            {
                out = {
                    {types_.unqualify(dest)},
                    b.ptr_cast(value_reg(b, x), types_.unqualify(dest), 1)
                };
            }
            else if (types_.reference(dest) && x.address != vm::invalid)
            {
                auto base = types_.get(dest).element;
                auto cat  = types_.get(dest).kind == TypeKind::RReference
                                ? Category::XValue
                                : Category::LValue;
                out       = {
                    {base, cat},
                    vm::invalid,
                    {},
                    x.address,
                    x.object,
                    x.temporary_root
                };
            }
            else
            {
                fail(Error::Unsupported, "unsupported const_cast");
            }
        }
        else if (
            s == "cast-expression" && k.size() == 4
            && tree.spelling(k[0]) == "("
        )
        {
            auto  dest = type_id(tree, k[1], scope);
            auto  x    = expression(tree, k[3], scope, b);
            auto  from = decay(types_, x.expr.type);
            auto& dt   = types_.get(dest);
            auto& ft   = types_.get(from);
            if (types_.is_void(dest))
            {
                out = {{types_.builtin(Builtin::Void)}, vm::invalid};
            }
            else if (types_.arithmetic(dest) && types_.arithmetic(x.expr.type))
            {
                out = {{types_.unqualify(dest)}, converted(b, x, dest, true)};
            }
            else if (dt.kind == TypeKind::Pointer)
            {
                if (x.expr.null_constant || is_nullptr(types_, from))
                {
                    auto r = b.reg();
                    b.emit({.op = vm::Op::Null, .dst = r});
                    out = {{types_.unqualify(dest)}, r};
                }
                else if (ft.kind == TypeKind::Pointer)
                {
                    out = {
                        {types_.unqualify(dest)},
                        b.ptr_cast(value_reg(b, x), types_.unqualify(dest), 0)
                    };
                }
                else if (types_.integral(from))
                {
                    out = {
                        {types_.unqualify(dest)},
                        b.ptr_cast(value_reg(b, x), types_.unqualify(dest), 2)
                    };
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "unsupported C-style pointer cast"
                    );
                }
            }
            else if (
                types_.integral(dest)
                && (ft.kind == TypeKind::Pointer || is_nullptr(types_, from))
            )
            {
                if (types_.integral(dest)->format.boolean)
                {
                    out = {
                        {types_.unqualify(dest)},
                        converted(b, x, dest, true)
                    };
                }
                else
                {
                    out = {
                        {types_.unqualify(dest)},
                        b.ptr_cast(
                            value_reg(b, x),
                            types_.unqualify(dest),
                            3,
                            types_.integral(dest)->format
                        )
                    };
                }
            }
            else if (
                types_.get(dest).kind == TypeKind::Enum
                && types_.arithmetic(from)
            )
            {
                out = {
                    {types_.unqualify(dest)},
                    b.cast(value_reg(b, x), types_.representation(dest)->format)
                };
            }
            else
            {
                if (!types_.integral(dest)
                    || !types_.representation(x.expr.type))
                {
                    fail(Error::Unsupported, "unsupported C-style cast");
                }
                out = {
                    {types_.unqualify(dest)},
                    b.cast(value_reg(b, x), types_.integral(dest)->format)
                };
            }
        }
        else if (
            (s == "post-increment-expression"
             || s == "post-decrement-expression"
             || (s == "unary-expression" && k.size() == 2
                 && (tree.spelling(k[0]) == "++"
                     || tree.spelling(k[0]) == "--")))
            && k.size() == 2
        )
        {
            bool post    = s != "unary-expression";
            bool is_inc  = tree.spelling(k[post ? 1 : 0]) == "++";
            auto x       = expression(tree, k[post ? 0 : 1], scope, b);
            auto op_name = std::string(is_inc ? "operator++" : "operator--");
            if (has_method(x.expr.type, op_name))
            {
                if (post)
                {
                    EvalExpr dummy{
                        {types_.builtin(Builtin::Int), Category::PRValue},
                        b.integer(
                            Integer::make(
                                types_.integral(types_.builtin(Builtin::Int))
                                    ->format,
                                0
                            )
                        )
                    };
                    out = invoke_method(
                        b,
                        x,
                        method_set(x.expr.type, op_name),
                        std::span<EvalExpr const>(&dummy, 1)
                    );
                }
                else
                {
                    out = invoke_method(
                        b,
                        x,
                        method_set(x.expr.type, op_name),
                        {}
                    );
                }
                publish_expr(n, out);
                return out;
            }
            if ((!x.symbol && x.address == vm::invalid)
                || (x.address == vm::invalid && !b.locals.contains(x.symbol))
                || x.expr.category != Category::LValue)
            {
                fail(
                    Error::Unsupported,
                    "increment requires an addressable lvalue"
                );
            }
            auto raw = types_.get(x.expr.type);
            if (contains(raw.cv, CV::Const)
                || (b.immediate_context && contains(raw.cv, CV::Volatile)))
            {
                fail(Error::Type, "invalid increment operand");
            }
            if (raw.kind == TypeKind::Pointer)
            {
                if (types_.is_void(raw.element))
                {
                    fail(Error::Type, "cannot increment void pointer");
                }
                auto initial = value_reg(b, x);
                auto old     = post ? b.reg() : initial;
                if (post)
                {
                    b.move(old, initial);
                }
                auto one    = b.integer(Integer::make({64, true, false}, 1));
                auto result = b.binary(
                    is_inc ? vm::Op::Offset : vm::Op::OffsetBack,
                    initial,
                    one,
                    element_stride(raw.element)
                );
                store_lvalue(b, x, result);
                if (post)
                {
                    out = {
                        {types_.unqualify(x.expr.type), Category::PRValue},
                        old
                    };
                }
                else
                {
                    out = x;
                }
            }
            else
            {
                auto fmt = types_.integral(x.expr.type);
                if (!fmt || fmt->format.boolean)
                {
                    fail(Error::Type, "invalid increment operand");
                }
                auto pt      = types_.promote(x.expr.type);
                auto pf      = types_.integral(pt)->format;
                auto initial = value_reg(b, x);
                auto old     = post ? b.reg() : initial;
                if (post)
                {
                    b.move(old, initial);
                }
                auto a      = b.cast(initial, pf);
                auto result = b.binary(
                    is_inc ? vm::Op::Add : vm::Op::Sub,
                    a,
                    b.integer(Integer::make(pf, 1))
                );
                store_lvalue(b, x, b.cast(result, fmt->format));
                if (post)
                {
                    out = {
                        {types_.unqualify(x.expr.type), Category::PRValue},
                        old
                    };
                }
                else
                {
                    out = x;
                }
            }
        }
        else if (s == "unary-expression" && k.size() == 2)
        {
            auto op = tree.single_spelling(k[0]);
            if (op == "&")
            {
                NodeId qnode = k[1];
                for (std::size_t wi = 0; wi < opt_.depth; ++wi)
                {
                    auto wk = tree.kids(qnode);
                    auto ws = tree.get(qnode).symbol;
                    if (ws == "qualified-id")
                    {
                        break;
                    }
                    if (wk.size() == 1
                        && (transparent_expression(ws)
                            || ws == "id-expression"))
                    {
                        qnode = wk.front();
                        continue;
                    }
                    break;
                }
                if (tree.get(qnode).symbol == "qualified-id")
                {
                    auto nns = tree.direct(qnode, "nested-name-specifier");
                    auto spn = tree.direct(qnode, "splice-specifier");
                    auto qts = tree.tokens(qnode, 64);
                    if (nns && !qts.empty())
                    {
                        auto nns_ts = tree.tokens(nns, 32);
                        if (!nns_ts.empty())
                        {
                            std::vector<std::string> qs;
                            bool                     abs = false;
                            for (auto tk : nns_ts)
                            {
                                if (tree.get(tk).token == Token::ScopeResolution
                                    && qs.empty())
                                {
                                    abs = true;
                                }
                                else if (
                                    tree.get(tk).token == Token::Identifier
                                )
                                {
                                    qs.push_back(tree.identifier(tk));
                                }
                            }
                            if (!qs.empty())
                            {
                                auto owner_r = qualified_lookup(
                                    scope,
                                    qs,
                                    tree.get(nns).span.range.begin,
                                    abs
                                );
                                if (owner_r.status == Status::Valid
                                    && owner_r.symbols.size() == 1)
                                {
                                    auto& odecl =
                                        scopes_.get(owner_r.symbols.front());
                                    if (odecl.kind == NameKind::Type
                                        && types_.get(odecl.type).kind
                                               == TypeKind::Record)
                                    {
                                        auto owner = odecl.type;
                                        (void)ensure_complete_record(owner);
                                        std::string mname;
                                        if (spn)
                                        {
                                            auto mr = splice(tree, spn, scope);
                                            if (mr.kind == ReflectKind::Entity
                                                && mr.symbol
                                                && reflected_fields_.contains(
                                                    mr.symbol
                                                ))
                                            {
                                                mname =
                                                    scopes_.get(mr.symbol).name;
                                            }
                                        }
                                        else if (
                                            tree.get(qts.back()).token
                                            == Token::Identifier
                                        )
                                        {
                                            mname = tree.identifier(qts.back());
                                        }
                                        if (!mname.empty())
                                        {
                                            auto mem =
                                                find_member(owner, mname);
                                            if (mem.member)
                                            {
                                                if (mem.member->is_bitfield)
                                                    fail(Error::Type, "cannot form a pointer to a bit-field");
                                                member_ptrs_.push_back(
                                                    {owner,
                                                     mem.member->type,
                                                     mem.path,
                                                     mem.member->syntax}
                                                );
                                                auto ptr_t =
                                                    types_.member_pointer(
                                                        owner,
                                                        mem.member->type
                                                    );
                                                out = {
                                                    {ptr_t, Category::PRValue},
                                                    b.integer(
                                                        Integer::make(
                                                            {64, false, false},
                                                            member_ptrs_.size()
                                                        )
                                                    )
                                                };
                                                publish_expr(n, out);
                                                return out;
                                            }
                                            else
                                            {
                                                auto mset =
                                                    method_set(owner, mname);
                                                if (!mset.methods.empty())
                                                {
                                                    auto* mm =
                                                        mset.methods.front();
                                                    member_ptrs_.push_back(
                                                        {owner,
                                                         mm->declaration.type,
                                                         {},
                                                         mm->syntax,
                                                         true,
                                                         mname}
                                                    );
                                                    auto ptr_t =
                                                        types_.member_pointer(
                                                            owner,
                                                            mm->declaration.type
                                                        );
                                                    out = {
                                                        {ptr_t,
                                                         Category::PRValue},
                                                        b.integer(
                                                            Integer::make(
                                                                {64,
                                                                 false,
                                                                 false},
                                                                member_ptrs_
                                                                    .size()
                                                            )
                                                        )
                                                    };
                                                    publish_expr(n, out);
                                                    return out;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            auto x = expression(tree, k[1], scope, b);
            if (has_method(x.expr.type, "operator" + op))
            {
                out = invoke_method(
                    b,
                    x,
                    method_set(x.expr.type, "operator" + op),
                    {}
                );
                publish_expr(n, out);
                return out;
            }
            auto a = decay(types_, x.expr.type);
            if (op == "!")
            {
                auto reg =
                    types_.record(a)
                        ? converted(b, x, types_.builtin(Builtin::Bool), true)
                        : value_reg(b, x);
                if (!types_.record(a) && !scalar(types_, a))
                {
                    fail(Error::Unsupported, "non-scalar contextual bool");
                }
                out = {
                    {types_.builtin(Builtin::Bool)},
                    b.unary(vm::Op::Not, reg)
                };
            }
            else if (op == "+" || op == "-" || op == "~")
            {
                if (types_.get(a).kind == TypeKind::Enum
                    && !types_.get(a).scoped_enum)
                {
                    a = types_.get(a).element;
                }
                if (!types_.arithmetic(a) || (op == "~" && !types_.integral(a)))
                {
                    if (requirement_dependent(x)
                        && (types_.get(a).kind == TypeKind::Builtin
                            || types_.get(a).kind == TypeKind::Pointer))
                    {
                        fail(
                            Error::Substitution,
                            "invalid substituted unary operand"
                        );
                    }
                    fail(Error::Type, "invalid unary operand");
                }
                auto t = types_.promote(a);
                auto r =
                    types_.get(decay(types_, x.expr.type)).kind
                            == TypeKind::Enum
                        ? b.cast(value_reg(b, x), types_.integral(t)->format)
                        : arithmetic_cast(b, x, t);
                out = {
                    {t},
                    (!types_.integral(t) && !types_.floating(t)) ? b.trap(true)
                    : op == "+"
                        ? r
                        : b.unary(op == "-" ? vm::Op::Neg : vm::Op::BitNot, r)
                };
            }
            else if (op == "&")
            {
                if (x.expr.overload_set != 0)
                {
                    out = {
                        {x.expr.type,
                         Category::PRValue,
                         false,
                         x.expr.overload_set}
                    };
                    publish_expr(n, out);
                    return out;
                }
                if (x.expr.category != Category::LValue)
                {
                    fail(Error::Type, "address-of requires lvalue");
                }
                if (graph_->profile().version == ast::LanguageVersion::Cpp29Draft
                    && types_.get(x.expr.type).kind == TypeKind::MetaInfo
                    && reflection_constants_.contains(x.symbol))
                {
                    out = {{types_.pointer(x.expr.type)}};
                    out.meta_pointee = x.symbol;
                }
                else if (x.union_owner != vm::invalid)
                {
                    auto ptr = b.reg();
                    b.emit(
                        {.op  = vm::Op::Project,
                         .dst = ptr,
                         .a   = x.union_owner,
                         .aux = x.union_slot}
                    );
                    out = {{types_.pointer(x.expr.type)}, ptr};
                }
                else if (
                    x.symbol && scopes_.get(x.symbol).kind == NameKind::Function
                )
                {
                    if (immediate_functions_.contains(x.symbol))
                    {
                        fail(
                            Error::Type,
                            "cannot take address of immediate function"
                        );
                    }
                    if (deleted_functions_.contains(x.symbol))
                    {
                        fail(
                            Error::Deleted,
                            "cannot take address of deleted function"
                        );
                    }
                    out = {
                        {types_.pointer(x.expr.type)},
                        x.reg != vm::invalid ? x.reg : b.trap(true)
                    };
                }
                else if (x.address != vm::invalid)
                {
                    out = {{types_.pointer(x.expr.type)}, x.address};
                }
                else if (auto gid = ensure_constant_global(x.symbol))
                {
                    out = {{types_.pointer(x.expr.type)}, b.global_addr(*gid)};
                }
                else
                {
                    out = {
                        {types_.pointer(x.expr.type)},
                        types_.get(x.expr.type).kind == TypeKind::Array
                                && x.reg != vm::invalid
                            ? x.reg
                            : b.trap(true)
                    };
                }
            }
            else if (op == "*")
            {
                auto& p = types_.get(a);
                if (p.kind != TypeKind::Pointer || types_.is_void(p.element))
                {
                    if (requirement_dependent(x)
                        && (p.kind == TypeKind::Builtin
                            || p.kind == TypeKind::Pointer))
                    {
                        fail(
                            Error::Substitution,
                            "invalid substituted dereference"
                        );
                    }
                    fail(Error::Type, "invalid dereference");
                }
                if (x.meta_pointee)
                {
                    out = {{p.element, Category::LValue}, vm::invalid, x.meta_pointee};
                    out.reflection = reflection_constants_.at(x.meta_pointee);
                }
                else if (types_.get(p.element).kind == TypeKind::Record)
                {
                    (void)ensure_complete_record(p.element);
                    if (x.object != vm::invalid && x.object == b.this_object)
                    {
                        out = object_expr(b, x.object, p.element);
                    }
                    else
                    {
                        out = object_expr(
                            b,
                            project_object(b, p.element, value_reg(b, x)),
                            p.element
                        );
                    }
                }
                else if (types_.get(p.element).kind == TypeKind::Array)
                {
                    // An array lvalue carries its base address in the value
                    // register, just like a reference to an array.
                    out = {{p.element, Category::LValue}, value_reg(b, x)};
                }
                else if (
                    types_.arithmetic(p.element)
                    || types_.get(p.element).kind == TypeKind::Pointer
                    || types_.get(p.element).kind == TypeKind::Enum
                )
                {
                    out = {
                        {p.element, Category::LValue},
                        vm::invalid,
                        {},
                        value_reg(b, x)
                    };
                }
                else
                {
                    out = {{p.element, Category::LValue}, b.trap(true)};
                }
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "unary expression alternative unsupported"
                );
            }
        }
        else if (
            s == "conditional-expression" && k.size() == 5
            && tree.spelling(k[1]) == "?"
        )
        {
            auto cond = expression(tree, k[0], scope, b);
            if (types_.record(cond.expr.type))
            {
                cond = {
                    {types_.builtin(Builtin::Bool)},
                    converted(b, cond, types_.builtin(Builtin::Bool), true)
                };
            }
            if (!scalar(types_, decay(types_, cond.expr.type)))
            {
                fail(Error::Type, "condition not scalar");
            }
            auto cond_reg      = value_reg(b, cond);
            auto pre_jump      = b.emit({.op = vm::Op::Jump});
            auto branch        = b.emit({.op = vm::Op::Branch, .a = cond_reg});
            b.code[branch].b   = b.pc() + 1;
            b.code[branch].aux = b.pc() + 1;
            b.code[pre_jump].aux = branch;
            auto result          = b.reg();
            auto yes             = b.pc();
            auto yes_temp_mark   = b.temporaries.size();
            auto x               = expression(tree, k[2], scope, b);
            auto yes_temp_end    = b.temporaries.size();
            auto move_yes        = b.emit(
                {.op  = vm::Op::Move,
                 .dst = result,
                 .a   = x.reg == vm::invalid ? result : x.reg}
            );
            auto jump         = b.emit({.op = vm::Op::Jump});
            auto no           = b.pc();
            auto no_temp_mark = b.temporaries.size();
            auto y            = expression(tree, k[4], scope, b);
            auto no_temp_end  = b.temporaries.size();
            auto dx           = decay(types_, x.expr.type),
                 dy           = decay(types_, y.expr.type);
            (void)ensure_complete_record(dx);
            (void)ensure_complete_record(dy);
            TypeId common{};
            bool   meta    = types_.get(dx).kind == TypeKind::MetaInfo
                             && types_.get(dy).kind == TypeKind::MetaInfo;
            bool   is_void = types_.is_void(dx) && types_.is_void(dy);
            bool   is_rec =
                (types_.record(dx)
                 || types_.get(types_.unqualify(dx)).kind == TypeKind::Record)
                && (types_.record(dy)
                    || types_.get(types_.unqualify(dy)).kind
                           == TypeKind::Record)
                && types_.unqualify(dx) == types_.unqualify(dy);
            if (meta)
            {
                common = types_.meta_info();
            }
            else if (is_void)
            {
                common = types_.builtin(Builtin::Void);
            }
            else if (is_rec)
            {
                common = types_.unqualify(dx);
            }
            else if (types_.arithmetic(dx) && types_.arithmetic(dy))
            {
                common = types_.common_arithmetic(dx, dy);
            }
            else if (
                types_.get(dx).kind == TypeKind::Enum
                && types_.unqualify(dx) == types_.unqualify(dy)
            )
            {
                common = types_.unqualify(dx);
            }
            else if (
                types_.get(dx).kind == TypeKind::Pointer
                && (types_.get(dy).kind == TypeKind::Pointer
                    || is_nullptr(types_, dy) || y.expr.null_constant)
            )
            {
                if (types_.get(dy).kind == TypeKind::Pointer
                    && types_.unqualify(types_.get(dx).element)
                           == types_.unqualify(types_.get(dy).element))
                {
                    common  = types_.pointer(types_.qualify(
                        types_.get(dx).element,
                        merge(types_.get(dx).cv, types_.get(dy).cv)
                    ));
                    auto ce = merge(
                        types_.get(types_.get(dx).element).cv,
                        types_.get(types_.get(dy).element).cv
                    );
                    common = types_.pointer(types_.qualify(
                        types_.unqualify(types_.get(dx).element),
                        ce
                    ));
                }
                else
                {
                    common = types_.unqualify(dx);
                }
            }
            else if (
                types_.get(dy).kind == TypeKind::Pointer
                && (is_nullptr(types_, dx) || x.expr.null_constant)
            )
            {
                common = types_.unqualify(dy);
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "conditional common type needs further rules"
                );
            }
            bool both_lval =
                (x.expr.category == Category::LValue
                 && y.expr.category == Category::LValue);
            bool both_xval =
                (x.expr.category == Category::XValue
                 && y.expr.category == Category::XValue);
            if ((both_lval || both_xval)
                && types_.unqualify(x.expr.type)
                       == types_.unqualify(y.expr.type)
                && !is_void
                && (x.address != vm::invalid || x.object != vm::invalid)
                && (y.address != vm::invalid || y.object != vm::invalid)
                && types_.get(dx).kind != TypeKind::Array)
            {
                auto res_cat = both_lval ? Category::LValue : Category::XValue;
                auto xaddr   = x.address != vm::invalid
                                   ? x.address
                                   : b.objects.at(x.object).address;
                auto yaddr   = y.address != vm::invalid
                                   ? y.address
                                   : b.objects.at(y.object).address;
                auto cv_m    = merge(
                    types_.get(x.expr.type).cv,
                    types_.get(y.expr.type).cv
                );
                auto ltype = types_.qualify(common, cv_m);
                b.move(result, yaddr);
                auto skip     = b.emit({.op = vm::Op::Jump});
                auto cast_yes = b.pc();
                b.move(result, xaddr);
                auto end           = b.pc();
                b.code[move_yes]   = {.op = vm::Op::Jump, .aux = cast_yes};
                b.code[jump].aux   = end;
                b.code[skip].aux   = end;
                b.code[branch].b   = yes;
                b.code[branch].aux = no;
                out = (is_rec && types_.record(types_.unqualify(ltype)))
                          ? object_expr(
                                b,
                                project_object(b, ltype, result),
                                ltype,
                                res_cat
                            )
                          : EvalExpr{{ltype, res_cat}, vm::invalid, {}, result};
            }
            else if (is_void)
            {
                auto end           = b.pc();
                b.code[move_yes]   = {.op = vm::Op::Jump, .aux = end};
                b.code[jump].aux   = end;
                b.code[branch].b   = yes;
                b.code[branch].aux = no;
                out                = {{common}, vm::invalid};
            }
            else if (is_rec)
            {
                if (!types_.record(common))
                {
                    auto end           = b.pc();
                    b.code[move_yes]   = {.op = vm::Op::Jump, .aux = end};
                    b.code[jump].aux   = end;
                    b.code[branch].b   = yes;
                    b.code[branch].aux = no;
                    Category cat  = (x.expr.category == Category::XValue
                                     && y.expr.category == Category::XValue)
                                        ? Category::XValue
                                        : Category::PRValue;
                    auto     cv_m = (cat == Category::XValue)
                                        ? merge(
                                              types_.get(x.expr.type).cv,
                                              types_.get(y.expr.type).cv
                                          )
                                        : CV::None;
                    out = {{types_.qualify(common, cv_m), cat}, vm::invalid};
                }
                else
                {
                    auto no_to_copy = b.emit({.op = vm::Op::Jump});
                    auto dispatch   = b.pc();
                    auto res_obj    = temporary_object(b, common);
                    b.emit({.op = vm::Op::Jump, .aux = branch});
                    auto copy_no           = b.pc();
                    b.code[pre_jump].aux   = dispatch;
                    b.code[no_to_copy].aux = copy_no;
                    auto copy_no_temp_mark = b.temporaries.size();
                    copy_initialize_aggregate(
                        b,
                        res_obj,
                        record_source(b, y, common)
                    );
                    for (auto i = b.temporaries.size(); i > copy_no_temp_mark;
                         --i)
                    {
                        if (b.temporaries[i - 1] != vm::invalid)
                        {
                            destroy_projection(b, b.temporaries[i - 1]);
                            b.temporaries[i - 1] = vm::invalid;
                        }
                    }
                    for (auto i = no_temp_end; i > no_temp_mark; --i)
                    {
                        if (b.temporaries[i - 1] != vm::invalid)
                        {
                            destroy_projection(b, b.temporaries[i - 1]);
                            b.temporaries[i - 1] = vm::invalid;
                        }
                    }
                    auto skip               = b.emit({.op = vm::Op::Jump});
                    auto cast_yes           = b.pc();
                    auto copy_yes_temp_mark = b.temporaries.size();
                    copy_initialize_aggregate(
                        b,
                        res_obj,
                        record_source(b, x, common)
                    );
                    for (auto i = b.temporaries.size(); i > copy_yes_temp_mark;
                         --i)
                    {
                        if (b.temporaries[i - 1] != vm::invalid)
                        {
                            destroy_projection(b, b.temporaries[i - 1]);
                            b.temporaries[i - 1] = vm::invalid;
                        }
                    }
                    for (auto i = yes_temp_end; i > yes_temp_mark; --i)
                    {
                        if (b.temporaries[i - 1] != vm::invalid)
                        {
                            destroy_projection(b, b.temporaries[i - 1]);
                            b.temporaries[i - 1] = vm::invalid;
                        }
                    }
                    auto end           = b.pc();
                    b.code[move_yes]   = {.op = vm::Op::Jump, .aux = cast_yes};
                    b.code[jump].aux   = end;
                    b.code[skip].aux   = end;
                    b.code[branch].b   = yes;
                    b.code[branch].aux = no;
                    arm_destructor(b, res_obj);
                    b.temporaries.push_back(res_obj);
                    out = object_expr(b, res_obj, common, Category::PRValue);
                    out.temporary_root = res_obj;
                }
            }
            else
            {
                if (types_.floating(common))
                {
                    (void)float_width(common);
                }
                auto yr = meta ? meta_reg(b, y)
                          : types_.arithmetic(common)
                              ? arithmetic_cast(b, y, common)
                              : converted(b, y, common);
                b.move(result, yr);
                auto skip     = b.emit({.op = vm::Op::Jump});
                auto cast_yes = b.pc();
                auto xr       = meta ? meta_reg(b, x)
                                : types_.arithmetic(common)
                                    ? arithmetic_cast(b, x, common)
                                    : converted(b, x, common);
                b.move(result, xr);
                auto end           = b.pc();
                b.code[move_yes]   = {.op = vm::Op::Jump, .aux = cast_yes};
                b.code[jump].aux   = end;
                b.code[skip].aux   = end;
                b.code[branch].b   = yes;
                b.code[branch].aux = no;
                out                = {{common}, result};
            }
        }
        else if (
            s == "compare-expression" && k.size() == 3
            && tree.single_spelling(k[1]) == "<=>"
        )
        {
            auto lhs = expression(tree, k[0], scope, b);
            auto rhs = expression(tree, k[2], scope, b);
            if (has_method(lhs.expr.type, "operator<=>"))
            {
                if (types_.record(rhs.expr.type)
                    && (lhs.expr.type != rhs.expr.type
                        || lhs.expr.category != rhs.expr.category))
                {
                    fail(
                        Error::Unsupported,
                        "asymmetric reversed comparison candidates not lowered"
                    );
                }
                out = invoke_method(
                    b,
                    lhs,
                    method_set(lhs.expr.type, "operator<=>"),
                    std::span<EvalExpr const>(&rhs, 1)
                );
            }
            else if (!try_nonmember_binary(
                         b,
                         scope,
                         tree.get(k[1]).span.range.begin,
                         "operator<=>",
                         lhs,
                         rhs,
                         out,
                         false
                     ))
            {
                fail(
                    Error::Unsupported,
                    "builtin or nonmember three-way comparison not lowered"
                );
            }
        }
        else if (is_binary_level(s) && k.size() == 3)
        {
            auto op = binary_operator(tree.single_spelling(k[1]));
            if (!op)
            {
                fail(
                    Error::Unsupported,
                    "operator needs additional semantic rules"
                );
            }
            if (*op == Operator::Assign || compound_assignment(*op))
            {
                auto rhs = [&]() -> EvalExpr
                {
                    auto init = clause_init(tree, k[2]);
                    if (!init.list || *op != Operator::Assign)
                        return expression(tree, k[2], scope, b);

                    // Deduce the destination without executing it. C++ sequences
                    // the initializer before the lvalue, including subscripts.
                    TypeId type;
                    {
                        SuppressPublish guard(*this);
                        Builder probe = b;
                        type = types_.unqualify(expression(tree, k[0], scope, probe).expr.type);
                    }
                    auto* rec = types_.record(type);
                    if (!rec || !rec->aggregate || has_method(type, "operator="))
                        fail(Error::Unsupported, "list assignment requires aggregate with implicit assignment");
                    auto id = allocate_object(b, type);
                    init.copy = true;
                    initialize_object(tree, id, init, scope, b, true, true);
                    b.temporaries.push_back(id);
                    return object_expr(b, id, type, Category::PRValue);
                };
                auto y = rhs();
                if (types_.record(y.expr.type))
                {
                    auto x = expression(tree, k[0], scope, b);
                    if (*op == Operator::Assign && x.union_owner != vm::invalid
                        && types_.record(x.expr.type))
                    {
                        auto ptr = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = ptr,
                             .a   = x.union_owner,
                             .aux = x.union_slot}
                        );
                        x.object  = project_object(b, x.expr.type, ptr);
                        x.address = ptr;
                    }
                    auto spelling = "operator" + tree.single_spelling(k[1]);
                    if (has_method(x.expr.type, spelling))
                    {
                        bool use_method = true;
                        if (*op == Operator::Assign
                            && types_.unqualify(x.expr.type)
                                   == types_.unqualify(y.expr.type))
                        {
                            auto ux    = types_.unqualify(x.expr.type);
                            use_method = false;
                            for (auto* m : method_set(ux, spelling).methods)
                            {
                                auto& sig = types_.get(m->declaration.type);
                                if (sig.parameters.size() == 1
                                    && types_.unqualify(types_.remove_reference(
                                           sig.parameters[0]
                                       )) == ux)
                                {
                                    use_method = true;
                                    break;
                                }
                            }
                        }
                        if (use_method)
                        {
                            auto result = invoke_method(
                                b,
                                x,
                                method_set(x.expr.type, spelling),
                                std::span<EvalExpr const>(&y, 1)
                            );
                            publish_expr(n, result);
                            return result;
                        }
                    }
                    if (*op == Operator::Assign && !types_.record(x.expr.type))
                    {
                        if (x.expr.category != Category::LValue)
                        {
                            fail(
                                Error::Type,
                                "assignment requires modifiable lvalue"
                            );
                        }
                        if (contains(types_.get(x.expr.type).cv, CV::Const))
                        {
                            fail(Error::NotModifiable, "const assignment");
                        }
                        auto target = types_.unqualify(x.expr.type);
                        auto cr     = converted(b, y, target);
                        store_lvalue(b, x, cr);
                        out      = x;
                        out.expr = {x.expr.type, Category::LValue};
                        publish_expr(n, out);
                        return out;
                    }
                    if (*op != Operator::Assign || y.object == vm::invalid)
                    {
                        fail(
                            Error::Unsupported,
                            "compound or nonaddressable record assignment"
                        );
                    }
                    if (x.expr.category != Category::LValue
                        || x.object == vm::invalid
                        || !types_.record(x.expr.type))
                    {
                        fail(
                            Error::Unsupported,
                            "record assignment needs addressable record "
                            "operands"
                        );
                    }
                    auto conversion = convert(types_, y.expr, x.expr.type);
                    require(conversion.status, Error::Conversion);
                    if (contains(types_.get(x.expr.type).cv, CV::Const))
                    {
                        fail(Error::NotModifiable, "const record assignment");
                    }
                    if (contains(types_.get(y.expr.type).cv, CV::Volatile))
                    {
                        fail(Error::Unsupported, "volatile record assignment");
                    }
                    validate_record_assignment(x.expr.type);
                    copy_object(b, x.object, record_source(b, y, x.expr.type));
                    publish_expr(n, x);
                    return x;
                }
                if (types_.get(y.expr.type).kind == TypeKind::MetaInfo)
                {
                    if (*op != Operator::Assign || !b.immediate_context)
                    {
                        fail(
                            Error::Unsupported,
                            "reflection assignment requires consteval simple "
                            "assignment"
                        );
                    }
                    auto value = meta_reg(b, y);
                    auto saved = b.reg();
                    b.move(saved, value);
                    auto x = expression(tree, k[0], scope, b);
                    if (types_.get(x.expr.type).kind != TypeKind::MetaInfo)
                    {
                        fail(
                            Error::Type,
                            "reflection assignment requires reflection target"
                        );
                    }
                    store_lvalue(b, x, saved);
                    publish_expr(n, x);
                    return x;
                }
                auto yr = value_reg(b, y);
                if (yr == vm::invalid)
                {
                    fail(Error::Unsupported, "assignment RHS has no value");
                }
                auto save = b.reg();
                b.move(save, yr);
                y.reg         = save;
                y.address     = vm::invalid;
                auto x        = expression(tree, k[0], scope, b);
                auto spelling = "operator" + tree.single_spelling(k[1]);
                if (has_method(x.expr.type, spelling))
                {
                    auto result = invoke_method(
                        b,
                        x,
                        method_set(x.expr.type, spelling),
                        std::span<EvalExpr const>(&y, 1)
                    );
                    publish_expr(n, result);
                    return result;
                }
                auto r = rules_.binary(*op, x.expr, y.expr);
                if (r.status != Status::Valid && *op == Operator::Assign
                    && types_.get(x.expr.type).kind == TypeKind::Enum
                    && types_.unqualify(x.expr.type)
                           == types_.unqualify(y.expr.type))
                {
                    if (x.expr.category != Category::LValue
                        || contains(types_.get(x.expr.type).cv, CV::Const))
                    {
                        fail(Error::NotModifiable, "non-modifiable lvalue");
                    }
                    auto yv = value_reg(b, y);
                    store_lvalue(b, x, yv);
                    out      = x;
                    out.expr = {x.expr.type, Category::LValue};
                    publish_expr(n, out);
                    return out;
                }
                require_binary(r, x, y);
                std::uint32_t result;
                if (*op == Operator::Assign)
                {
                    result = converted(b, y, r.right);
                }
                else if (
                    (*op == Operator::AddAssign
                     || *op == Operator::SubtractAssign)
                    && types_.get(r.left).kind == TypeKind::Pointer
                    && types_.integral(r.right)
                )
                {
                    if (types_.is_void(types_.get(r.left).element))
                    {
                        fail(Error::Type, "cannot adjust void pointer");
                    }
                    result = b.binary(
                        *op == Operator::SubtractAssign ? vm::Op::OffsetBack
                                                        : vm::Op::Offset,
                        value_reg(b, x),
                        arithmetic_cast(b, y, r.right),
                        element_stride(types_.get(r.left).element)
                    );
                }
                else
                {
                    if (!types_.arithmetic(r.left)
                        || !types_.arithmetic(r.right)
                        || !types_.arithmetic(x.expr.type))
                    {
                        fail(
                            Error::Unsupported,
                            "non-arithmetic compound assignment lowering"
                        );
                    }
                    constexpr vm::Op ops[] = {
                        vm::Op::Add,
                        vm::Op::Sub,
                        vm::Op::Mul,
                        vm::Op::Div,
                        vm::Op::Rem,
                        vm::Op::And,
                        vm::Op::Or,
                        vm::Op::Xor,
                        vm::Op::Shl,
                        vm::Op::Shr
                    };
                    auto temp = b.binary(
                        ops[unsigned(underlying(*op))],
                        arithmetic_cast(b, x, r.left),
                        arithmetic_cast(b, y, r.right)
                    );
                    result = types_.floating(x.expr.type)
                                 ? b.float_cast(temp, float_width(x.expr.type))
                                 : b.cast(
                                       temp,
                                       types_.integral(x.expr.type)->format
                                   );
                }
                store_lvalue(b, x, result);
                out      = x;
                out.expr = r.expression;
            }
            else
            {
                auto x = expression(tree, k[0], scope, b);
                if (types_.get(x.expr.type).kind == TypeKind::MetaInfo)
                {
                    if (*op != Operator::Equal && *op != Operator::NotEqual)
                    {
                        fail(
                            Error::Unsupported,
                            "reflection operator outside equality subset"
                        );
                    }
                    auto y = expression(tree, k[2], scope, b);
                    if (types_.get(y.expr.type).kind != TypeKind::MetaInfo)
                    {
                        fail(
                            Error::Type,
                            "reflection comparison requires two reflection "
                            "values"
                        );
                    }
                    auto a = meta_reg(b, x), c = meta_reg(b, y);
                    out = {
                        {types_.builtin(Builtin::Bool)},
                        b.binary(
                            *op == Operator::Equal ? vm::Op::Eq : vm::Op::Ne,
                            a,
                            c
                        )
                    };
                    publish_expr(n, out);
                    return out;
                }
                auto spelling = "operator" + tree.single_spelling(k[1]);
                auto has_binary_method = [&](TypeId tid, std::string_view mname)
                {
                    if (!has_method(tid, mname))
                    {
                        return false;
                    }
                    auto ms = method_set(tid, mname);
                    for (auto* m : ms.methods)
                    {
                        auto&       msig = types_.get(m->declaration.type);
                        std::size_t req  = 0;
                        for (auto& mp : m->declaration.parameters)
                        {
                            if (!mp.default_expr)
                            {
                                ++req;
                            }
                        }
                        if (msig.variadic
                            || (req <= 1 && msig.parameters.size() >= 1))
                        {
                            return true;
                        }
                    }
                    return false;
                };
                auto collect_op_member_tmpls = [&](TypeId             rec_t,
                                                   std::string const& nm)
                    -> std::vector<std::pair<TypeId, SymbolId>>
                {
                    std::vector<std::pair<TypeId, SymbolId>> res;
                    auto u0 = types_.unqualify(types_.remove_reference(rec_t));
                    if (!types_.record(u0))
                    {
                        return res;
                    }
                    std::set<SymbolId> seen;
                    auto visit = [&](auto&& self, TypeId ct) -> void
                    {
                        auto ut = types_.unqualify(types_.remove_reference(ct));
                        auto ent = types_.get(ut).entity;
                        if (auto nit = nominal_scopes_.find(ent);
                            nit != nominal_scopes_.end())
                        {
                            for (auto sym : scopes_.existing(nit->second, nm))
                            {
                                if (ast_function_templates_.contains(sym)
                                    && seen.insert(sym).second)
                                {
                                    res.emplace_back(ut, sym);
                                }
                            }
                        }
                        if (auto* r = types_.record(ut))
                        {
                            for (auto& bs : r->bases)
                            {
                                self(self, bs.type);
                            }
                        }
                    };
                    visit(visit, u0);
                    return res;
                };
                auto try_member_binary = [&](std::string const& mname,
                                             EvalExpr const&    lhs,
                                             EvalExpr const&    rhs,
                                             EvalExpr&          res_out,
                                             bool&              had_m) -> bool
                {
                    bool has_m = has_binary_method(lhs.expr.type, mname);
                    auto op_tmpls =
                        collect_op_member_tmpls(lhs.expr.type, mname);
                    if (has_m)
                    {
                        had_m                = true;
                        auto              ms = method_set(lhs.expr.type, mname);
                        std::vector<Expr> margs{lhs.expr, rhs.expr};
                        std::vector<Candidate> mcands;
                        for (std::size_t i = 0; i < ms.methods.size(); ++i)
                        {
                            auto& m = *ms.methods[i];
                            if (m.from_template && !op_tmpls.empty())
                            {
                                continue;
                            }
                            if (m.ref == '&'
                                && lhs.expr.category != Category::LValue
                                && !contains(m.cv, CV::Const))
                            {
                                continue;
                            }
                            if (m.ref == 'r'
                                && lhs.expr.category == Category::LValue)
                            {
                                continue;
                            }
                            auto params =
                                types_.get(m.declaration.type).parameters;
                            params.insert(
                                params.begin(),
                                method_object_parameter(
                                    m,
                                    ms.owner,
                                    lhs.expr.category
                                )
                            );
                            std::size_t dcnt = 0;
                            if (auto dit =
                                    method_default_exprs_.find(m.function);
                                dit != method_default_exprs_.end())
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
                            mcands.push_back(
                                {.id          = i + 1,
                                 .parameters  = std::move(params),
                                 .constraints = Status::Valid,
                                 .variadic    = false,
                                 .defaults    = dcnt}
                            );
                        }
                        auto sel = overload_with(
                            types_,
                            mcands,
                            margs,
                            [&](Expr e, TypeId to)
                            {
                                return conversion_sequence(e, to);
                            }
                        );
                        if (sel.status == Status::Valid
                            || sel.error == Error::Ambiguous)
                        {
                            res_out = invoke_method(
                                b,
                                lhs,
                                ms,
                                std::span<EvalExpr const>(&rhs, 1)
                            );
                            return true;
                        }
                    }
                    if (!op_tmpls.empty())
                    {
                        struct ResetProbe
                        {
                            Session&                       s;
                            std::size_t                    saved;
                            std::optional<SuppressPublish> sp;
                            explicit ResetProbe(Session& sx)
                                : s(sx)
                                , saved(sx.probe_depth_)
                            {
                                if (saved && !sx.suppress_publish_depth_)
                                {
                                    sp.emplace(sx);
                                }
                                sx.probe_depth_ = 0;
                            }
                            ~ResetProbe()
                            {
                                s.probe_depth_ = saved;
                            }
                        } rp{*this};
                        std::vector<std::pair<TypeId, std::size_t>> inst_idx;
                        for (auto [owner_t, tsym] : op_tmpls)
                        {
                            try
                            {
                                if (auto midx = instantiate_member_template(
                                        owner_t,
                                        tsym,
                                        std::span<Expr const>(&rhs.expr, 1),
                                        {}
                                    ))
                                {
                                    inst_idx.emplace_back(owner_t, *midx);
                                }
                            }
                            catch (Failure const&)
                            {}
                        }
                        if (!inst_idx.empty())
                        {
                            auto chosen_owner = inst_idx.front().first;
                            MethodSet
                                  tset{chosen_owner, {}, true, false, false};
                            auto& rvec = record_methods_.at(
                                types_.get(chosen_owner).entity
                            );
                            for (auto [owner_t, idx] : inst_idx)
                            {
                                if (owner_t == chosen_owner)
                                {
                                    tset.methods.push_back(&rvec.at(idx));
                                }
                            }
                            res_out = invoke_method(
                                b,
                                lhs,
                                tset,
                                std::span<EvalExpr const>(&rhs, 1)
                            );
                            return true;
                        }
                    }
                    return false;
                };
                if (has_binary_method(x.expr.type, spelling)
                    || !collect_op_member_tmpls(x.expr.type, spelling).empty())
                {
                    auto     y = expression(tree, k[2], scope, b);
                    EvalExpr mres;
                    bool     had_m = false;
                    if (try_member_binary(spelling, x, y, mres, had_m))
                    {
                        publish_expr(n, mres);
                        return mres;
                    }
                    if (try_nonmember_binary(
                            b,
                            scope,
                            tree.get(k[1]).span.range.begin,
                            spelling,
                            x,
                            y,
                            out
                        ))
                    {
                        publish_expr(n, out);
                        return out;
                    }
                    if (had_m)
                    {
                        auto result = invoke_method(
                            b,
                            x,
                            method_set(x.expr.type, spelling),
                            std::span<EvalExpr const>(&y, 1)
                        );
                        publish_expr(n, result);
                        return result;
                    }
                    fail(
                        Error::NoCandidate,
                        ("no viable overload for '" + spelling + "'").c_str()
                    );
                }
                if (*op == Operator::NotEqual
                    && (has_binary_method(x.expr.type, "operator==")
                        || !collect_op_member_tmpls(x.expr.type, "operator==")
                                .empty()))
                {
                    auto     y = expression(tree, k[2], scope, b);
                    EvalExpr eq;
                    bool     had_m = false;
                    if (try_member_binary("operator==", x, y, eq, had_m))
                    {
                        out = {
                            {types_.builtin(Builtin::Bool)},
                            b.unary(vm::Op::Not, value_reg(b, eq))
                        };
                        publish_expr(n, out);
                        return out;
                    }
                    if (try_nonmember_binary(
                            b,
                            scope,
                            tree.get(k[1]).span.range.begin,
                            spelling,
                            x,
                            y,
                            out
                        ))
                    {
                        publish_expr(n, out);
                        return out;
                    }
                    if (had_m)
                    {
                        eq = invoke_method(
                            b,
                            x,
                            method_set(x.expr.type, "operator=="),
                            std::span<EvalExpr const>(&y, 1)
                        );
                        out = {
                            {types_.builtin(Builtin::Bool)},
                            b.unary(vm::Op::Not, value_reg(b, eq))
                        };
                        publish_expr(n, out);
                        return out;
                    }
                }
                if (*op == Operator::LogicalAnd || *op == Operator::LogicalOr)
                {
                    if (types_.record(x.expr.type))
                    {
                        x = {
                            {types_.builtin(Builtin::Bool)},
                            converted(b, x, types_.builtin(Builtin::Bool), true)
                        };
                    }
                    auto xr = value_reg(b, x);
                    if (xr == vm::invalid)
                    {
                        fail(
                            Error::Unsupported,
                            "logical operand has no VM representation"
                        );
                    }
                    auto branch      = b.emit({.op = vm::Op::Branch, .a = xr});
                    auto result      = b.reg();
                    auto rhs         = b.pc();
                    b.code[branch].b = rhs;
                    b.code[branch].aux = rhs;
                    NoTemporary no_temporaries(b);
                    auto        y = expression(tree, k[2], scope, b);
                    if (types_.record(y.expr.type))
                    {
                        y = {
                            {types_.builtin(Builtin::Bool)},
                            converted(b, y, types_.builtin(Builtin::Bool), true)
                        };
                    }
                    auto rule = rules_.binary(*op, x.expr, y.expr);
                    require_binary(rule, x, y);
                    auto yr = b.cast(value_reg(b, y), {1, false, true});
                    b.move(result, yr);
                    auto jump     = b.emit({.op = vm::Op::Jump});
                    auto short_pc = b.pc();
                    b.move(
                        result,
                        b.integer(Integer::truth(*op == Operator::LogicalOr))
                    );
                    auto end = b.pc();
                    b.code[branch].b =
                        *op == Operator::LogicalAnd ? rhs : short_pc;
                    b.code[branch].aux =
                        *op == Operator::LogicalAnd ? short_pc : rhs;
                    b.code[jump].aux = end;
                    out              = {rule.expression, result};
                }
                else
                {
                    if (*op != Operator::Comma && !types_.record(x.expr.type))
                    {
                        auto xr = value_reg(b, x);
                        if (xr != vm::invalid)
                        {
                            auto save = b.reg();
                            b.move(save, xr);
                            x.reg     = save;
                            x.address = vm::invalid;
                        }
                    }
                    auto y                 = expression(tree, k[2], scope, b);
                    auto is_record_or_enum = [&](TypeId tid)
                    {
                        auto u = types_.unqualify(decay(types_, tid));
                        (void)ensure_complete_record(u);
                        return types_.record(u)
                               || types_.get(u).kind == TypeKind::Record
                               || types_.get(u).kind == TypeKind::Enum;
                    };
                    bool binary_user_operands =
                        is_record_or_enum(x.expr.type)
                        || is_record_or_enum(y.expr.type);
                    if (binary_user_operands)
                    {
                        if (try_nonmember_binary(
                                b,
                                scope,
                                tree.get(k[1]).span.range.begin,
                                spelling,
                                x,
                                y,
                                out
                            ))
                        {
                            publish_expr(n, out);
                            return out;
                        }
                    }
                    if (*op >= Operator::Equal && *op <= Operator::GreaterEqual
                        && types_.get(x.expr.type).kind == TypeKind::Array
                        && types_.get(y.expr.type).kind == TypeKind::Array)
                    {
                        fail(
                            Error::Type,
                            "comparison between two array expressions is "
                            "deprecated/removed"
                        );
                    }
                    auto r = rules_.binary(*op, x.expr, y.expr);
                    if (r.status != Status::Valid && *op >= Operator::Equal
                        && *op <= Operator::GreaterEqual
                        && native_member_offset_type_
                        && (types_.unqualify(x.expr.type)
                                == native_member_offset_type_
                            || types_.unqualify(y.expr.type)
                                   == native_member_offset_type_))
                    {
                        auto get_bytes = [&](EvalExpr const& ev) -> EvalExpr
                        {
                            if (types_.unqualify(ev.expr.type)
                                    == native_member_offset_type_
                                && ev.object != vm::invalid
                                && !b.objects.at(ev.object).children.empty())
                            {
                                auto ll_t = types_.builtin(Builtin::LongLong);
                                return object_expr(
                                    b,
                                    b.objects.at(ev.object).children[0],
                                    ll_t,
                                    Category::LValue
                                );
                            }
                            return ev;
                        };
                        auto bx = get_bytes(x), by = get_bytes(y);
                        auto br = rules_.binary(*op, bx.expr, by.expr);
                        if (br.status == Status::Valid)
                        {
                            constexpr vm::Op ops[] = {
                                vm::Op::Eq,
                                vm::Op::Ne,
                                vm::Op::Lt,
                                vm::Op::Le,
                                vm::Op::Gt,
                                vm::Op::Ge
                            };
                            out.expr = {
                                types_.builtin(Builtin::Bool),
                                Category::PRValue
                            };
                            out.reg = b.binary(
                                ops[unsigned(*op) - unsigned(Operator::Equal)],
                                arithmetic_cast(b, bx, br.left),
                                arithmetic_cast(b, by, br.right)
                            );
                            publish_expr(n, out);
                            return out;
                        }
                    }
                    if (r.status != Status::Valid && *op >= Operator::Equal
                        && *op <= Operator::GreaterEqual
                        && types_.get(x.expr.type).kind == TypeKind::Enum
                        && types_.unqualify(x.expr.type)
                               == types_.unqualify(y.expr.type))
                    {
                        constexpr vm::Op ops[] = {
                            vm::Op::Eq,
                            vm::Op::Ne,
                            vm::Op::Lt,
                            vm::Op::Le,
                            vm::Op::Gt,
                            vm::Op::Ge
                        };
                        out.expr = {
                            types_.builtin(Builtin::Bool),
                            Category::PRValue
                        };
                        out.reg = b.binary(
                            ops[unsigned(*op) - unsigned(Operator::Equal)],
                            value_reg(b, x),
                            value_reg(b, y)
                        );
                        publish_expr(n, out);
                        return out;
                    }
                    if (r.status != Status::Valid && *op < Operator::Assign
                        && *op != Operator::LogicalAnd
                        && *op != Operator::LogicalOr)
                    {
                        auto xt = types_.unqualify(decay(types_, x.expr.type));
                        auto yt = types_.unqualify(decay(types_, y.expr.type));
                        if ((types_.unscoped_enum(xt) && types_.unscoped_enum(yt) && xt != yt)
                            || (types_.unscoped_enum(xt) && types_.floating(yt))
                            || (types_.unscoped_enum(yt) && types_.floating(xt)))
                            fail(Error::Type, "invalid arithmetic between different enumeration or floating-point types");
                        auto promote_unscoped = [&](EvalExpr& ev) -> bool
                        {
                            auto ut =
                                types_.unqualify(decay(types_, ev.expr.type));
                            auto& ti = types_.get(ut);
                            if (ti.kind == TypeKind::Enum && !ti.scoped_enum)
                            {
                                auto pt = types_.promote(ti.element);
                                auto pr = b.cast(
                                    value_reg(b, ev),
                                    types_.integral(pt)->format
                                );
                                ev = {{pt, Category::PRValue}, pr};
                                return true;
                            }
                            return false;
                        };
                        EvalExpr ex = x, ey = y;
                        bool     px = promote_unscoped(ex),
                                 py = promote_unscoped(ey);
                        if ((px || py)
                            && types_.arithmetic(decay(types_, ex.expr.type))
                            && types_.arithmetic(decay(types_, ey.expr.type)))
                        {
                            auto pr = rules_.binary(*op, ex.expr, ey.expr);
                            if (pr.status == Status::Valid)
                            {
                                out.expr               = pr.expression;
                                constexpr vm::Op ops[] = {
                                    vm::Op::Add,
                                    vm::Op::Sub,
                                    vm::Op::Mul,
                                    vm::Op::Div,
                                    vm::Op::Rem,
                                    vm::Op::And,
                                    vm::Op::Or,
                                    vm::Op::Xor,
                                    vm::Op::Shl,
                                    vm::Op::Shr,
                                    vm::Op::Eq,
                                    vm::Op::Ne,
                                    vm::Op::Lt,
                                    vm::Op::Le,
                                    vm::Op::Gt,
                                    vm::Op::Ge
                                };
                                out.reg = b.binary(
                                    ops[unsigned(*op)],
                                    arithmetic_cast(b, ex, pr.left),
                                    arithmetic_cast(b, ey, pr.right)
                                );
                                publish_expr(n, out);
                                return out;
                            }
                        }
                    }
                    if (r.status != Status::Valid && binary_user_operands
                        && !(
                            r.status == Status::Invalid
                            && (requirement_dependent(x)
                                || requirement_dependent(y))
                        ))
                    {
                        auto detail = std::move(last_binary_op_failure_);
                        last_binary_op_failure_.clear();
                        std::string msg = "no match for '" + spelling + "'";
                        if (!detail.empty())
                        {
                            msg += " (" + detail + ")";
                        }
                        fail_diag(
                            Error::NoCandidate,
                            static_cast<std::uint32_t>(
                                diagnostics::ErrorCode::
                                    OverloadNoMatchingOperator
                            ),
                            msg,
                            to_diag_span(tree, k[1])
                        );
                    }
                    last_binary_op_failure_.clear();
                    require_binary(r, x, y);
                    out.expr = r.expression;
                    if (*op == Operator::Comma)
                    {
                        out      = y;
                        out.expr = r.expression;
                    }
                    else if (
                        r.action == Action::PointerAdd
                        || r.action == Action::PointerSubtract
                    )
                    {
                        auto ptr = types_.get(r.left).kind == TypeKind::Pointer;
                        auto base  = ptr ? value_reg(b, x) : value_reg(b, y);
                        auto idx   = ptr ? arithmetic_cast(b, y, r.right)
                                         : arithmetic_cast(b, x, r.left);
                        auto ptype = ptr ? r.left : r.right;
                        out.reg    = b.binary(
                            r.action == Action::PointerSubtract
                                ? vm::Op::OffsetBack
                                : vm::Op::Offset,
                            base,
                            idx,
                            element_stride(types_.get(ptype).element)
                        );
                    }
                    else if (r.action == Action::PointerDifference)
                    {
                        auto dst = b.reg();
                        b.emit(
                            {.op  = vm::Op::PointerDiff,
                             .dst = dst,
                             .a   = value_reg(b, x),
                             .b   = value_reg(b, y),
                             .aux = element_stride(types_.get(r.left).element),
                             .format =
                                 types_.integral(r.expression.type)->format}
                        );
                        out.reg = dst;
                    }
                    else if (
                        types_.arithmetic(r.left) && types_.arithmetic(r.right)
                    )
                    {
                        constexpr vm::Op ops[] = {
                            vm::Op::Add,
                            vm::Op::Sub,
                            vm::Op::Mul,
                            vm::Op::Div,
                            vm::Op::Rem,
                            vm::Op::And,
                            vm::Op::Or,
                            vm::Op::Xor,
                            vm::Op::Shl,
                            vm::Op::Shr,
                            vm::Op::Eq,
                            vm::Op::Ne,
                            vm::Op::Lt,
                            vm::Op::Le,
                            vm::Op::Gt,
                            vm::Op::Ge
                        };
                        out.reg = b.binary(
                            ops[unsigned(*op)],
                            arithmetic_cast(b, x, r.left),
                            arithmetic_cast(b, y, r.right)
                        );
                    }
                    else if (
                        *op >= Operator::Equal && *op <= Operator::GreaterEqual
                        && (types_.get(r.left).kind == TypeKind::Pointer
                            || types_.get(r.right).kind == TypeKind::Pointer
                            || is_nullptr(types_, r.left)
                            || is_nullptr(types_, r.right))
                    )
                    {
                        auto ptr_value = [&](EvalExpr const& v, TypeId target)
                        {
                            if (v.expr.null_constant)
                            {
                                auto reg = b.reg();
                                b.emit({.op = vm::Op::Null, .dst = reg});
                                return reg;
                            }
                            if (types_.get(target).kind == TypeKind::Pointer
                                && types_.get(decay(types_, v.expr.type)).kind
                                       == TypeKind::Pointer)
                            {
                                return converted(b, v, target);
                            }
                            return value_reg(b, v);
                        };
                        constexpr vm::Op ops[] = {
                            vm::Op::Eq,
                            vm::Op::Ne,
                            vm::Op::Lt,
                            vm::Op::Le,
                            vm::Op::Gt,
                            vm::Op::Ge
                        };
                        out.reg = b.binary(
                            ops[unsigned(*op) - unsigned(Operator::Equal)],
                            ptr_value(x, r.left),
                            ptr_value(y, r.right)
                        );
                    }
                    else
                    {
                        out.reg = b.trap(true);
                    }
                }
            }
        }
        else if (k.size() == 1 && transparent_expression(s))
        {
            out = expression(tree, k[0], scope, b);
        }
        else
        {
            fail(Error::Unsupported, "unimplemented expression production");
        }
        publish_expr(n, out);
        return out;
    }

    NodeId Session::constraint_core(Tree& tree, NodeId n)
    {
        for (std::size_t fuel = opt_.depth; fuel; --fuel)
        {
            auto s = tree.get(n).symbol;
            auto k = tree.kids(n);
            if (s == "requires-clause")
            {
                if (k.size() != 2 || tree.spelling(k[0]) != "requires")
                {
                    fail(Error::Conflict, "constraint clause shape");
                }
                n = k[1];
                continue;
            }
            if (k.size() == 1
                && (transparent_expression(s)
                    || s == "constraint-logical-and-expression"
                    || s == "constraint-logical-or-expression"))
            {
                n = k[0];
                continue;
            }
            if (s == "primary-expression" && k.size() == 3
                && tree.spelling(k[0]) == "(" && tree.spelling(k[2]) == ")")
            {
                n = k[1];
                continue;
            }
            return n;
        }
        fail(Error::Budget, "constraint wrapper depth");
    }

    bool Session::satisfies_constraint(
        Tree&   tree,
        NodeId  original,
        ScopeId scope
    )
    {
        Depth guard(*this);
        auto  n      = constraint_core(tree, original);
        auto  symbol = tree.get(n).symbol;
        auto  k      = tree.kids(n);
        bool  value  = false;
        if ((symbol == "constraint-logical-and-expression"
             || symbol == "constraint-logical-or-expression"
             || symbol == "logical-and-expression"
             || symbol == "logical-or-expression")
            && k.size() == 3)
        {
            auto op = tree.spelling(k[1]);
            if (op == "&&")
            {
                value = satisfies_constraint(tree, k[0], scope)
                        && satisfies_constraint(tree, k[2], scope);
            }
            else if (op == "||")
            {
                value = satisfies_constraint(tree, k[0], scope)
                        || satisfies_constraint(tree, k[2], scope);
            }
            else
            {
                fail(Error::Conflict, "constraint logical operator");
            }
        }
        else
        {
            ConstraintEval evaluation(*this);
            try
            {
                Builder b(opt_.lowering);
                b.immediate_context = true;
                b.object_scopes.emplace_back();
                auto x = expression(tree, n, scope, b);
                if (types_.unqualify(x.expr.type)
                    != types_.builtin(Builtin::Bool))
                {
                    fail(
                        Error::Type,
                        "atomic constraint expression must have type bool"
                    );
                }
                auto reg = value_reg(b, x);
                auto r   = evaluate(std::move(b), reg);
                if (r.status != Status::Valid)
                {
                    fail(r.error, r.message.c_str());
                }
                auto v = std::get_if<Integer>(&r.value);
                if (!v || !v->format.boolean)
                {
                    fail(
                        Error::Conflict,
                        "constraint evaluation did not return bool"
                    );
                }
                value = v->truth();
            }
            catch (Failure const& e)
            {
                if (e.code() != Error::Substitution)
                {
                    throw;
                }
                value = false;
            }
        }
        publish(
            original,
            st::Field(st::Facet::Constraints),
            st::Value::boolean(value)
        );
        return value;
    }

    bool Session::builtin_noexcept(Tree& tree, NodeId n)
    {
        Depth guard(*this);
        n      = tree.unwrap_optional(n);
        auto s = tree.get(n).symbol;
        auto k = tree.kids(n);
        if (s == "Token")
        {
            return true;
        }
        if (s == "id-expression" || s == "unqualified-id")
        {
            return tree.collect(n, "simple-template-id", 2).empty();
        }
        if (s == "unary-expression"
            && ((k.size() == 4
                 && (tree.spelling(k[0]) == "sizeof"
                     || tree.spelling(k[0]) == "alignof"))
                || (k.size() == 2 && tree.spelling(k[0]) == "sizeof")))
        {
            return true;
        }
        if (s == "primary-expression" && k.size() == 3
            && tree.spelling(k[0]) == "(" && tree.spelling(k[2]) == ")")
        {
            return builtin_noexcept(tree, k[1]);
        }
        if (k.size() == 1 && transparent_expression(s))
        {
            return builtin_noexcept(tree, k[0]);
        }
        if (s == "unary-expression" && k.size() == 2)
        {
            auto op = tree.single_spelling(k[0]);
            return (op == "*" || op == "&" || op == "+" || op == "-"
                    || op == "~" || op == "!")
                   && builtin_noexcept(tree, k[1]);
        }
        if (is_binary_level(s) && k.size() == 3)
        {
            auto op = binary_operator(tree.single_spelling(k[1]));
            return op && *op != Operator::Assign && !compound_assignment(*op)
                   && builtin_noexcept(tree, k[0])
                   && builtin_noexcept(tree, k[2]);
        }
        return false;
    }

    bool Session::requires_expression(Tree& tree, NodeId n, ScopeId scope)
    {
        Depth guard(*this);
        auto  body = tree.direct(n, "requirement-body");
        if (!body)
        {
            fail(Error::Conflict, "requires body shape");
        }
        Probe          probe(*this);
        ConstraintEval evaluation(*this);
        auto           local = scopes_.create(tree.get(n).span.file, scope);

        struct Close
        {
            Session&    s;
            ScopeId     id;
            std::size_t mark;

            ~Close()
            {
                s.requirement_values_.resize(mark);
                s.scopes_.close(id);
            }
        } close{*this, local, requirement_values_.size()};

        scope = local;
        std::vector<std::pair<SymbolId, TypeId>> req_params;
        if (auto list = tree.direct(n, "requirement-parameter-list"))
        {
            auto tokens = tree.tokens(list, 4096);
            if (std::ranges::any_of(
                    tokens,
                    [&](auto t)
                    {
                        return tree.get(t).token == Token::Ellipsis;
                    }
                ))
            {
                fail(Error::Unsupported, "requires parameter packs");
            }
            for (auto p : tree.collect(list, "parameter-declaration", 4096))
            {
                auto sp = tree.direct(p, "decl-specifier-seq"),
                     dn = tree.direct(p, "declarator");
                if (!sp || !dn)
                {
                    fail(Error::Unsupported, "unnamed requires parameter");
                }
                for (auto q : tree.kids(p))
                {
                    q = tree.unwrap_optional(q);
                    if (q != sp && q != dn)
                    {
                        fail(
                            Error::Unsupported,
                            "requires parameter modifiers/defaults"
                        );
                    }
                }
                auto spec = specifiers(tree, sp, scope);
                if (spec.automatic || spec.constant || spec.immediate
                    || spec.constinit_ || spec.external || spec.static_
                    || spec.typedef_)
                {
                    fail(Error::Unsupported, "requires parameter specifier");
                }
                bool dep = substituted_type_name(tree, sp, scope);
                Decl dec;
                try
                {
                    dec = declarator(tree, dn, spec.type, scope);
                }
                catch (Failure const& e)
                {
                    if (dep && types_.is_void(spec.type)
                        && e.code() == Error::Type)
                    {
                        return false;
                    }
                    throw;
                }
                if (!dec.name_token)
                {
                    fail(Error::Unsupported, "unnamed requires parameter");
                }
                if (types_.is_void(dec.type))
                {
                    if (dep)
                    {
                        return false;
                    }
                    fail(
                        Error::Type,
                        "requires parameter cannot have type void"
                    );
                }
                auto name = tree.identifier(dec.name_token);
                if (!scopes_.existing(scope, name).empty())
                {
                    fail(Error::Type, "duplicate requires parameter");
                }
                for (auto id : bound_types_)
                {
                    if (scopes_.get(id).name == name)
                    {
                        fail(
                            Error::Type,
                            "requires parameter shadows template parameter"
                        );
                    }
                }
                auto  type = dec.type;
                auto& ty   = types_.get(type);
                if (ty.kind == TypeKind::Array)
                {
                    type = types_.pointer(ty.element);
                }
                else if (ty.kind == TypeKind::Function)
                {
                    type = types_.pointer(type);
                }
                auto tok = tree.get(dec.name_token);
                auto id  = scopes_.declare(
                    scope,
                    {name,
                     NameKind::Variable,
                     type,
                     p,
                     tok.span.file,
                     tok.span.range.end()}
                );
                req_params.emplace_back(id, type);
                if (dep)
                {
                    requirement_values_.push_back(id);
                }
            }
        }
        for (auto requirement :
             tree.collect(body, "requirement", opt_.max_region_nodes))
        {
            auto k = tree.kids(requirement);
            if (k.size() != 1)
            {
                fail(Error::Conflict, "requirement wrapper");
            }
            auto r      = k.front();
            auto symbol = tree.get(r).symbol;
            try
            {
                if (symbol == "nested-requirement")
                {
                    auto expr = tree.direct(r, "constraint-expression");
                    if (!expr)
                    {
                        fail(Error::Conflict, "nested requirement shape");
                    }
                    if (!satisfies_constraint(tree, expr, scope))
                    {
                        return false;
                    }
                }
                else if (symbol == "type-requirement")
                {
                    auto ts = tree.tokens(r, 4096);
                    if (ts.size() < 3
                        || tree.get(ts.front()).token != Token::KwTypename
                        || tree.get(ts.back()).token != Token::Semicolon)
                    {
                        fail(Error::Conflict, "type requirement shape");
                    }
                    auto sids = tree.collect(
                        r,
                        "simple-template-id",
                        opt_.max_region_nodes
                    );
                    NodeId outer_sid{};
                    for (auto c : sids)
                    {
                        if (!outer_sid
                            || tree.get(c).span.range.length
                                   > tree.get(outer_sid).span.range.length)
                        {
                            outer_sid = c;
                        }
                    }
                    auto lookup_member_type = [&](TypeId           base_ty,
                                                  std::string_view mname,
                                                  NodeId err_node) -> TypeId
                    {
                        TypeId cur = types_.unqualify(base_ty);
                        (void)ensure_complete_record(cur);
                        auto& tv = types_.get(cur);
                        if (tv.kind != TypeKind::Record)
                        {
                            fail(
                                Error::Type,
                                "typename member lookup requires record type"
                            );
                        }
                        auto ms_it = nominal_scopes_.find(tv.entity);
                        if (ms_it == nominal_scopes_.end())
                        {
                            fail(
                                Error::Type,
                                "incomplete record in typename-specifier"
                            );
                        }
                        auto found = scopes_.lookup(
                            ms_it->second,
                            mname,
                            std::numeric_limits<ast::ByteOffset>::max(),
                            true
                        );
                        if (found.status != Status::Valid)
                        {
                            walk_bases(
                                cur,
                                [&](TypeId bt, std::span<std::uint32_t const>)
                                {
                                    if (found.status == Status::Valid)
                                    {
                                        return;
                                    }
                                    auto bms = nominal_scopes_.find(
                                        types_.get(bt).entity
                                    );
                                    if (bms != nominal_scopes_.end())
                                    {
                                        auto bf = scopes_.lookup(
                                            bms->second,
                                            mname,
                                            std::numeric_limits<
                                                ast::ByteOffset>::max(),
                                            true
                                        );
                                        if (bf.status == Status::Valid)
                                        {
                                            found = bf;
                                        }
                                    }
                                },
                                true
                            );
                        }
                        if (found.status != Status::Valid
                            || found.symbols.size() != 1)
                        {
                            fail(
                                Error::Type,
                                "member type not found in type requirement"
                            );
                        }
                        auto& md = scopes_.get(found.symbols.front());
                        if (md.kind != NameKind::Type)
                        {
                            fail(
                                Error::Type,
                                "typename member does not name a type"
                            );
                        }
                        (void)err_node;
                        return md.type;
                    };
                    if (outer_sid)
                    {
                        auto sid_r   = tree.get(outer_sid).span.range;
                        bool pre_abs = false;
                        std::vector<std::string> pre_names, tail_names;
                        for (std::size_t ti = 1; ti + 1 < ts.size(); ++ti)
                        {
                            auto tk = tree.get(ts[ti]).token;
                            auto tr = tree.get(ts[ti]).span.range;
                            if (tr.end() <= sid_r.begin)
                            {
                                if (tk == Token::ScopeResolution
                                    && pre_names.empty())
                                {
                                    pre_abs = true;
                                }
                                else if (tk == Token::Identifier)
                                {
                                    pre_names.push_back(
                                        tree.identifier(ts[ti])
                                    );
                                }
                            }
                            else if (tr.begin >= sid_r.end())
                            {
                                if (tk == Token::Identifier)
                                {
                                    tail_names.push_back(
                                        tree.identifier(ts[ti])
                                    );
                                }
                            }
                        }
                        SymbolId tsym{};
                        if (!pre_names.empty())
                        {
                            auto tname_node =
                                tree.direct(outer_sid, "template-name");
                            auto ttok = tname_node
                                            ? tree.simple_identifier(tname_node)
                                            : NodeId{};
                            pre_names.push_back(tree.identifier(ttok));
                            auto fq = qualified_lookup(
                                scope,
                                pre_names,
                                tree.get(ttok).span.range.begin,
                                pre_abs
                            );
                            if (fq.status != Status::Valid
                                || fq.symbols.size() != 1)
                            {
                                fail(
                                    Error::Type,
                                    "undeclared qualified template in type "
                                    "requirement"
                                );
                            }
                            tsym = fq.symbols.front();
                        }
                        TypeId cur_ty = instantiate_type(
                            tree,
                            outer_sid,
                            scope,
                            NodeId{},
                            tsym
                        );
                        for (auto& tn : tail_names)
                        {
                            cur_ty = lookup_member_type(cur_ty, tn, r);
                        }
                    }
                    else
                    {
                        bool                     abs = false;
                        std::vector<std::string> qn;
                        for (std::size_t ti = 1; ti + 1 < ts.size(); ++ti)
                        {
                            auto tk = tree.get(ts[ti]).token;
                            if (tk == Token::ScopeResolution && qn.empty())
                            {
                                abs = true;
                            }
                            else if (tk == Token::Identifier)
                            {
                                qn.push_back(tree.identifier(ts[ti]));
                            }
                            else if (tk != Token::ScopeResolution)
                            {
                                fail(
                                    Error::Unsupported,
                                    "complex dependent type requirement"
                                );
                            }
                        }
                        if (qn.empty())
                        {
                            fail(Error::Type, "empty type requirement");
                        }
                        auto fq = qualified_lookup(
                            scope,
                            qn,
                            tree.get(ts[1]).span.range.begin,
                            abs
                        );
                        if (fq.status == Status::Valid
                            && fq.symbols.size() == 1)
                        {
                            if (scopes_.get(fq.symbols.front()).kind
                                != NameKind::Type)
                            {
                                fail(
                                    Error::Type,
                                    "type requirement does not name a type"
                                );
                            }
                        }
                        else if (qn.size() >= 2)
                        {
                            // Walk `[ns::]Record::member::...`
                            std::size_t split = 0;
                            SymbolId    base_sym{};
                            for (std::size_t klen = qn.size(); klen >= 1;
                                 --klen)
                            {
                                std::vector<std::string> prefix(
                                    qn.begin(),
                                    qn.begin() + std::ptrdiff_t(klen)
                                );
                                auto pq = qualified_lookup(
                                    scope,
                                    prefix,
                                    tree.get(ts[1]).span.range.begin,
                                    abs
                                );
                                if (pq.status == Status::Valid
                                    && pq.symbols.size() == 1
                                    && scopes_.get(pq.symbols.front()).kind
                                           == NameKind::Type)
                                {
                                    base_sym = pq.symbols.front();
                                    split    = klen;
                                    break;
                                }
                            }
                            if (!base_sym)
                            {
                                fail(
                                    Error::Type,
                                    "type requirement does not name a type"
                                );
                            }
                            TypeId cur_ty = scopes_.get(base_sym).type;
                            for (std::size_t k = split; k < qn.size(); ++k)
                            {
                                cur_ty = lookup_member_type(cur_ty, qn[k], r);
                            }
                        }
                        else
                        {
                            fail(
                                Error::Type,
                                "type requirement does not name a type"
                            );
                        }
                    }
                }
                else if (
                    symbol == "simple-requirement"
                    || symbol == "compound-requirement"
                )
                {
                    auto expr = tree.direct(r, "expression");
                    if (!expr)
                    {
                        fail(Error::Conflict, "expression requirement shape");
                    }
                    Builder b(opt_.lowering);
                    b.object_scopes.emplace_back();
                    for (auto [pid, ptype] : req_params)
                    {
                        auto base = types_.remove_reference(ptype);
                        if (ensure_complete_record(base))
                        {
                            auto obj = allocate_object(b, base);
                            b.record_locals.emplace(pid, obj);
                        }
                        else if (
                            types_.arithmetic(base)
                            || types_.get(base).kind == TypeKind::Pointer
                            || types_.get(base).kind == TypeKind::Enum
                            || types_.get(base).builtin == Builtin::Nullptr
                        )
                        {
                            auto obj = allocate_object(b, base);
                            b.reference_locals.emplace(
                                pid,
                                b.objects.at(obj).address
                            );
                        }
                        else if (types_.reference(ptype))
                        {
                            b.reference_locals.emplace(pid, b.reg());
                        }
                        else
                        {
                            b.locals.emplace(pid, b.reg());
                        }
                    }
                    bool prev_throw = b.may_throw;
                    b.may_throw     = false;
                    auto x          = expression(tree, expr, scope, b);
                    if (symbol == "compound-requirement")
                    {
                        if (auto ns = tree.direct(r, "noexcept-specifier"))
                        {
                            bool want_noex = true;
                            if (auto ce =
                                    tree.direct(ns, "constant-expression"))
                            {
                                want_noex =
                                    constant_expression(tree, ce, scope, true)
                                        .truth();
                            }
                            if (want_noex && b.may_throw)
                            {
                                return false;
                            }
                        }
                        if (auto rt = tree.direct(r, "return-type-requirement"))
                        {
                            auto tc = tree.direct(rt, "type-constraint");
                            if (!tc || tree.direct(tc, "nested-name-specifier"))
                            {
                                fail(
                                    Error::Unsupported,
                                    "qualified return-type constraint"
                                );
                            }
                            auto name = tree.direct(tc, "concept-name");
                            if (!name)
                            {
                                fail(
                                    Error::Conflict,
                                    "missing return-type concept"
                                );
                            }
                            auto sym = single_name(
                                tree,
                                tree.simple_identifier(name),
                                scope
                            );
                            if (!concepts_.contains(sym))
                            {
                                fail(
                                    Error::Type,
                                    "return-type constraint must name a concept"
                                );
                            }
                            auto args =
                                explicit_template_arguments(tree, tc, scope);
                            auto t = x.expr.type;
                            if (x.expr.category != Category::PRValue)
                            {
                                t = types_.ref(
                                    t,
                                    x.expr.category == Category::LValue
                                );
                            }
                            args.insert(
                                args.begin(),
                                templates::Argument::type_arg(t)
                            );
                            if (!evaluate_concept(sym, std::move(args)))
                            {
                                return false;
                            }
                        }
                    }
                }
                else
                {
                    fail(Error::Unsupported, "unknown requirement form");
                }
            }
            catch (Failure const& e)
            {
                if (e.code() == Error::Substitution || e.code() == Error::Type
                    || e.code() == Error::NoCandidate
                    || e.code() == Error::Conversion
                    || e.code() == Error::Missing || e.code() == Error::Deleted
                    || e.code() == Error::NotModifiable
                    || e.code() == Error::Ambiguous)
                {
                    return false;
                }
                throw;
            }
        }
        return true;
    }

    void Session::check_independent_constraint(
        Tree&                        tree,
        NodeId                       n,
        ScopeId                      scope,
        std::set<std::string> const& parameters
    )
    {
        Depth guard(*this);
        n           = constraint_core(tree, n);
        auto symbol = tree.get(n).symbol;
        auto k      = tree.kids(n);
        if ((symbol == "logical-and-expression"
             || symbol == "logical-or-expression"
             || symbol == "constraint-logical-and-expression"
             || symbol == "constraint-logical-or-expression")
            && k.size() == 3)
        {
            check_independent_constraint(tree, k[0], scope, parameters);
            check_independent_constraint(tree, k[2], scope, parameters);
            return;
        }
        for (auto token : tree.tokens(n, opt_.max_region_nodes))
        {
            if (tree.get(token).token == Token::Identifier
                && parameters.contains(tree.identifier(token)))
            {
                return;
            }
        }
        Probe   probe(*this);
        Builder b(opt_.lowering);
        b.object_scopes.emplace_back();
        (void)expression(tree, n, scope, b);
    }

    bool Session::evaluate_type_trait(
        std::string_view        trait,
        std::span<TypeId const> args
    )
    {
        Depth guard(*this);
        auto  unwrap_array = [&](TypeId id)
        {
            while (types_.get(id).kind == TypeKind::Array)
            {
                id = types_.get(id).element;
            }
            return id;
        };
        auto is_trivially_copyable_fn = [&](auto&& self, TypeId id) -> bool
        {
            if (types_.reference(id) || types_.is_void(id))
            {
                return false;
            }
            id      = types_.unqualify(unwrap_array(id));
            auto& t = types_.get(id);
            if (t.kind == TypeKind::Function || t.kind == TypeKind::Dependent)
            {
                return false;
            }
            if (types_.arithmetic(id) || t.kind == TypeKind::Enum
                || t.kind == TypeKind::Pointer
                || t.kind == TypeKind::MemberPointer
                || t.kind == TypeKind::MetaInfo || is_nullptr(types_, id))
            {
                return true;
            }
            (void)ensure_complete_record(id);
            auto* r = types_.record(id);
            if (!r || r->traits.polymorphic || r->traits.user_destructor
                || !r->virtual_bases.empty())
            {
                return false;
            }
            if (auto oit = record_operations_.find(t.entity);
                oit != record_operations_.end())
            {
                if (oit->second.destructor
                    && oit->second.destructor->body == SpecialBody::Compound)
                {
                    return false;
                }
                for (auto& c : oit->second.constructors)
                {
                    if ((c.copy || c.move) && c.body == SpecialBody::Compound)
                    {
                        return false;
                    }
                }
            }
            for (auto& base : r->bases)
            {
                if (!self(self, base.type))
                {
                    return false;
                }
            }
            for (auto& mem : r->members)
            {
                if (!types_.reference(mem.type) && !self(self, mem.type))
                {
                    return false;
                }
            }
            return true;
        };
        auto is_trivially_destructible_fn = [&](auto&& self, TypeId id) -> bool
        {
            if (types_.reference(id))
            {
                return true;
            }
            if (types_.is_void(id))
            {
                return false;
            }
            while (types_.get(id).kind == TypeKind::Array)
            {
                if (!types_.get(id).extent)
                {
                    return false;
                }
                id = types_.get(id).element;
            }
            id      = types_.unqualify(id);
            auto& t = types_.get(id);
            if (t.kind == TypeKind::Function || t.kind == TypeKind::Dependent)
            {
                return false;
            }
            if (types_.arithmetic(id) || t.kind == TypeKind::Enum
                || t.kind == TypeKind::Pointer
                || t.kind == TypeKind::MemberPointer
                || t.kind == TypeKind::MetaInfo || is_nullptr(types_, id))
            {
                return true;
            }
            (void)ensure_complete_record(id);
            auto* r = types_.record(id);
            if (!r || r->traits.polymorphic || r->traits.user_destructor)
            {
                return false;
            }
            if (auto oit = record_operations_.find(t.entity);
                oit != record_operations_.end() && oit->second.destructor
                && (oit->second.destructor->deleted()
                    || oit->second.destructor->body == SpecialBody::Compound))
            {
                return false;
            }
            for (auto& base : r->bases)
            {
                if (!self(self, base.type))
                {
                    return false;
                }
            }
            for (auto& mem : r->members)
            {
                if (!types_.reference(mem.type) && !self(self, mem.type))
                {
                    return false;
                }
            }
            return true;
        };
        auto declval_expr = [&](TypeId from)
        {
            auto cat = types_.get(from).kind == TypeKind::LReference
                           ? Category::LValue
                       : types_.get(from).kind == TypeKind::RReference
                           ? Category::XValue
                           : Category::PRValue;
            return Expr{types_.remove_reference(from), cat};
        };
        auto try_ast_ctor_templates = [&](TypeId                rec_ut,
                                          std::span<Expr const> exprs,
                                          bool require_non_explicit,
                                          bool require_nothrow) -> bool
        {
            auto nit = nominal_scopes_.find(types_.get(rec_ut).entity);
            if (nit == nominal_scopes_.end())
            {
                return false;
            }
            auto ctit = ast_ctor_templates_.find(nit->second);
            if (ctit == ast_ctor_templates_.end())
            {
                return false;
            }
            auto cname = reflection_identifier({ReflectKind::Type, rec_ut});
            for (auto const& ct : ctit->second)
            {
                auto saved_trace = last_unwind_trace_;
                try
                {
                    SuppressPublish sp_guard(*this);
                    auto            deduced_cargs =
                        deduce_ast_template_args(ct, exprs, {});
                    Tree ctree(*graph_, ct.file, opt_.max_region_nodes);
                    bool has_pack = !ct.params.empty() && ct.params.back().pack;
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
                            deduced_cargs[i],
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
                            (p.kind == templates::ArgKind::Type
                             || p.kind == templates::ArgKind::Template)
                                ? types_.nominal(TypeKind::Dependent, p.syntax)
                                : types_.builtin(Builtin::ULongLong);
                        auto nk   = p.kind == templates::ArgKind::Type
                                        ? NameKind::Type
                                    : p.kind == templates::ArgKind::Template
                                        ? NameKind::Template
                                        : NameKind::Variable;
                        auto psym = scopes_.declare(
                            inner,
                            {p.name, nk, dep, p.syntax, ct.file, 0}
                        );
                        pack_bindings.add(
                            psym,
                            std::span<templates::Argument const>(deduced_cargs)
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
                    if (src.form == SpecialBody::Deleted
                        || (require_non_explicit && src.explicit_))
                    {
                        continue;
                    }
                    auto dec = declarator(
                        ctree,
                        src.dec,
                        types_.builtin(Builtin::Void),
                        inner,
                        false,
                        false,
                        true
                    );
                    auto& sig = types_.get(dec.type);
                    if (sig.kind != TypeKind::Function)
                    {
                        continue;
                    }
                    std::size_t dcnt = std::size_t(
                        std::ranges::count_if(
                            dec.parameters,
                            [](Param const& prm)
                            {
                                return bool(prm.default_expr);
                            }
                        )
                    );
                    std::array<Candidate, 1> one_cand{Candidate{
                        .id          = 1,
                        .parameters  = sig.parameters,
                        .constraints = Status::Valid,
                        .variadic    = sig.variadic,
                        .deleted     = false,
                        .templated   = true,
                        .defaults    = dcnt
                    }};
                    auto                     sel = overload_with(
                        types_,
                        one_cand,
                        exprs,
                        [&](Expr e, TypeId to)
                        {
                            return conversion_sequence(e, to);
                        }
                    );
                    if (sel.status == Status::Valid
                        && (!require_nothrow || sig.noexcept_))
                    {
                        return true;
                    }
                }
                catch (Failure const& f)
                {
                    if (f.code() == Error::Budget)
                    {
                        throw;
                    }
                    last_unwind_trace_ = std::move(saved_trace);
                }
            }
            return false;
        };
        auto is_convertible = [&](TypeId from, TypeId to) -> bool
        {
            if (types_.is_void(from) && types_.is_void(to))
            {
                return true;
            }
            if (types_.is_void(from) || types_.is_void(to))
            {
                return false;
            }
            auto tk = types_.get(to).kind;
            if (tk == TypeKind::Function || tk == TypeKind::Array)
            {
                return false;
            }
            (void)ensure_complete_record(types_.remove_reference(from));
            (void)ensure_complete_record(types_.remove_reference(to));
            if (conversion_sequence(declval_expr(from), to).status
                == Status::Valid)
            {
                return true;
            }
            if (!types_.reference(to))
            {
                auto to_ut = types_.unqualify(to);
                if (types_.record(to_ut))
                {
                    std::array<Expr, 1> one_expr{declval_expr(from)};
                    if (try_ast_ctor_templates(to_ut, one_expr, true, false))
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        if (trait == "__is_trivially_copyable")
        {
            if (args.size() != 1)
            {
                fail(Error::Type, "__is_trivially_copyable expects 1 type");
            }
            return is_trivially_copyable_fn(is_trivially_copyable_fn, args[0]);
        }
        if (trait == "__is_trivially_destructible")
        {
            if (args.size() != 1)
            {
                fail(Error::Type, "__is_trivially_destructible expects 1 type");
            }
            return is_trivially_destructible_fn(
                is_trivially_destructible_fn,
                args[0]
            );
        }
        if (trait == "__is_empty")
        {
            if (args.size() != 1)
            {
                fail(Error::Type, "__is_empty expects 1 type");
            }
            auto u = types_.unqualify(args[0]);
            (void)ensure_complete_record(u);
            auto* r = types_.record(u);
            return r && !r->is_union && r->empty_class;
        }
        if (trait == "__is_final" || trait == "__is_abstract")
        {
            if (args.size() != 1)
                fail(Error::Type, "class trait requires one type");
            auto id = types_.unqualify(args[0]);
            if (types_.get(id).kind != TypeKind::Record)
                return false;
            (void)ensure_complete_record(id);
            if (!types_.record(id))
                fail(Error::Type, "class trait requires a complete class");
            return trait == "__is_final"
                ? final_records_.contains(types_.get(id).entity)
                : abstract_record(id);
        }
        if (trait == "__is_destructible" || trait == "__is_nothrow_destructible")
        {
            if (args.size() != 1)
                fail(Error::Type, "destruction trait requires one type");
            bool check_exception = trait == "__is_nothrow_destructible";
            auto test = [&](auto&& self, TypeId id, bool base) -> bool {
                if (types_.reference(id))
                    return true;
                while (types_.get(id).kind == TypeKind::Array)
                {
                    if (!types_.get(id).extent)
                        return false;
                    id = types_.get(id).element;
                }
                id = types_.unqualify(id);
                auto const& type = types_.get(id);
                if (types_.is_void(id) || type.kind == TypeKind::Function)
                    return false;
                if (type.kind != TypeKind::Record)
                    return true;
                (void)ensure_complete_record(id);
                auto const* record = types_.record(id);
                if (!record)
                    fail(Error::Type, "destruction trait requires a complete class");
                auto ops = record_operations_.find(type.entity);
                if (ops != record_operations_.end() && ops->second.destructor)
                {
                    auto const& dtor = *ops->second.destructor;
                    if (dtor.deleted() || (dtor.access != Access::Public
                        && !(base && dtor.access == Access::Protected)))
                        return false;
                    if (!check_exception)
                        return true;
                    if (types_.get(dtor.signature).noexcept_)
                        return true;
                    // With no explicit exception specification the exception
                    // behavior depends on the subobjects' destructors.
                    Tree decl(*graph_, graph_->info(dtor.syntax).file, opt_.max_region_nodes);
                    if (!decl.collect(dtor.syntax, "noexcept-specifier", opt_.max_region_nodes).empty())
                        return false;
                }
                for (auto const& bs : record->bases)
                    if (!self(self, bs.type, true))
                        return false;
                for (auto const& field : record->members)
                    if (!self(self, field.type, false))
                        return false;
                return true;
            };
            return test(test, args.front(), false);
        }
        if (trait == "__is_class")
        {
            if (args.size() != 1)
            {
                fail(Error::Type, "__is_class expects 1 type");
            }
            auto  u = types_.unqualify(args[0]);
            auto& t = types_.get(u);
            if (t.kind != TypeKind::Record)
            {
                return false;
            }
            if (auto* r = types_.record(u))
            {
                return !r->is_union;
            }
            auto kit = record_keys_.find(t.entity);
            return kit == record_keys_.end() ? true : !kit->second;
        }
        if (trait == "__is_enum")
        {
            if (args.size() != 1)
            {
                fail(Error::Type, "__is_enum expects 1 type");
            }
            return types_.get(types_.unqualify(args[0])).kind == TypeKind::Enum;
        }
        if (trait == "__is_base_of")
        {
            if (args.size() != 2)
            {
                fail(Error::Type, "__is_base_of expects 2 types");
            }
            auto  b = types_.unqualify(args[0]), d = types_.unqualify(args[1]);
            auto &bt = types_.get(b), &dt = types_.get(d);
            if (bt.kind != TypeKind::Record || dt.kind != TypeKind::Record)
            {
                return false;
            }
            if (b != d)
            {
                (void)ensure_complete_record(b);
                (void)ensure_complete_record(d);
            }
            auto* br = types_.record(b);
            auto* dr = types_.record(d);
            if ((br && br->is_union) || (dr && dr->is_union))
            {
                return false;
            }
            return b == d || is_derived_from_record(d, b);
        }
        if (trait == "__is_convertible_to")
        {
            if (args.size() != 2)
            {
                fail(Error::Type, "__is_convertible_to expects 2 types");
            }
            return is_convertible(args[0], args[1]);
        }
        if (trait == "__is_constructible"
            || trait == "__is_nothrow_constructible")
        {
            if (args.empty())
            {
                fail(
                    Error::Type,
                    "constructible trait requires at least 1 type"
                );
            }
            bool   check_nt = (trait == "__is_nothrow_constructible");
            TypeId target   = args[0];
            auto   cargs    = args.subspan(1);
            if (types_.is_void(target)
                || types_.get(target).kind == TypeKind::Function)
            {
                return false;
            }
            if (types_.get(target).kind == TypeKind::Array
                && !types_.get(target).extent)
            {
                return false;
            }
            if (types_.reference(target))
            {
                if (cargs.size() != 1)
                {
                    return false;
                }
                return conversion_sequence(declval_expr(cargs[0]), target)
                           .status
                       == Status::Valid;
            }
            auto  ut      = types_.unqualify(target);
            auto& ut_info = types_.get(ut);
            if (types_.arithmetic(ut) || ut_info.kind == TypeKind::Pointer
                || ut_info.kind == TypeKind::MemberPointer
                || ut_info.kind == TypeKind::Enum || is_nullptr(types_, ut))
            {
                if (cargs.empty())
                {
                    return true;
                }
                if (cargs.size() > 1)
                {
                    return false;
                }
                if (is_convertible(cargs[0], ut))
                {
                    return true;
                }
                auto from = decay(types_, types_.remove_reference(cargs[0]));
                if (ut_info.kind == TypeKind::Pointer
                    && (types_.get(from).kind == TypeKind::Pointer
                        || is_nullptr(types_, from)))
                {
                    return true;
                }
                if (ut_info.kind == TypeKind::Enum && types_.arithmetic(from))
                {
                    return true;
                }
                if (types_.arithmetic(ut) && types_.arithmetic(from))
                {
                    return true;
                }
                if (types_.integral(ut) && types_.integral(ut)->format.boolean
                    && types_.get(from).kind == TypeKind::Pointer)
                {
                    return true;
                }
                return false;
            }
            (void)ensure_complete_record(ut);
            if (auto* rec = types_.record(ut))
            {
                auto ctor_defaults = [&](std::uint32_t fn_id) -> std::size_t
                {
                    if (auto dit = ctor_default_exprs_.find(fn_id);
                        dit != ctor_default_exprs_.end())
                    {
                        return std::size_t(
                            std::ranges::count_if(
                                dit->second,
                                [](auto const& p)
                                {
                                    return bool(p.first);
                                }
                            )
                        );
                    }
                    return 0;
                };
                auto oit = record_operations_.find(ut_info.entity);
                if (oit != record_operations_.end() && oit->second.destructor
                    && oit->second.destructor->deleted())
                {
                    return false;
                }
                if (cargs.empty())
                {
                    if (!rec->traits.user_constructor)
                    {
                        return !check_nt || rec->trivial_default
                               || !rec->traits.polymorphic;
                    }
                    if (oit != record_operations_.end())
                    {
                        for (auto& c : oit->second.constructors)
                        {
                            auto& sig = types_.get(c.signature);
                            if (!c.deleted()
                                && sig.parameters.size()
                                       <= ctor_defaults(c.function))
                            {
                                return !check_nt || sig.noexcept_;
                            }
                        }
                    }
                    return try_ast_ctor_templates(ut, {}, false, check_nt);
                }
                if (cargs.size() == 1
                    && types_.unqualify(types_.remove_reference(cargs[0])) == ut
                    && (!rec->traits.user_constructor))
                {
                    return !check_nt || rec->trivial_default;
                }
                std::vector<Expr> exprs;
                exprs.reserve(cargs.size());
                for (auto a : cargs)
                {
                    exprs.push_back(declval_expr(a));
                }
                if (oit != record_operations_.end())
                {
                    std::vector<Candidate> candidates;
                    for (std::size_t i = 0; i < oit->second.constructors.size();
                         ++i)
                    {
                        auto& c    = oit->second.constructors[i];
                        auto  dcnt = ctor_defaults(c.function);
                        if (!c.copy && !c.move)
                        {
                            candidates.push_back(
                                {.id = i + 1,
                                 .parameters =
                                     types_.get(c.signature).parameters,
                                 .constraints = Status::Valid,
                                 .variadic    = false,
                                 .deleted     = c.deleted(),
                                 .templated   = false,
                                 .defaults    = dcnt}
                            );
                        }
                        else if (
                            cargs.size() == 1
                            && types_.unqualify(
                                   types_.remove_reference(cargs[0])
                               ) == ut
                        )
                        {
                            candidates.push_back(
                                {.id = i + 1,
                                 .parameters =
                                     types_.get(c.signature).parameters,
                                 .constraints = Status::Valid,
                                 .variadic    = false,
                                 .deleted     = c.deleted(),
                                 .templated   = false,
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
                    if (selected.status == Status::Valid)
                    {
                        auto& c =
                            oit->second.constructors.at(selected.candidate - 1);
                        if (c.deleted())
                        {
                            return false;
                        }
                        return !check_nt || types_.get(c.signature).noexcept_;
                    }
                }
                return try_ast_ctor_templates(ut, exprs, false, check_nt);
            }
            return false;
        }
        fail(Error::InvalidBytecode, "unknown compiler type trait");
    }

    void Session::fill_variable_defaults(
        VariableTemplate const&           v,
        std::vector<templates::Argument>& args
    )
    {
        bool has_pack =
            !v.parameters.empty() && v.parameters.back().parameter.pack;
        std::size_t fixed_count =
            has_pack ? v.parameters.size() - 1 : v.parameters.size();
        if (has_pack)
        {
            if (args.size() < fixed_count)
            {
                fail(Error::Type, "missing variable template argument");
            }
            return;
        }
        if (args.size() > v.parameters.size())
        {
            fail(Error::Type, "surplus variable template arguments");
        }
        if (args.size() == v.parameters.size())
        {
            return;
        }
        bool need_scope = false;
        for (std::size_t i = args.size(); i < v.parameters.size(); ++i)
        {
            auto& p = v.parameters[i];
            if (!p.parameter.default_value)
            {
                if (!p.default_syntax)
                {
                    fail(Error::Type, "missing variable template argument");
                }
                need_scope = true;
            }
        }
        if (!need_scope)
        {
            for (std::size_t i = args.size(); i < v.parameters.size(); ++i)
            {
                args.push_back(*v.parameters[i].parameter.default_value);
            }
            return;
        }
        auto file = graph_->info(v.origin).file;
        Tree tree(*graph_, file, opt_.max_region_nodes);
        auto inner = scopes_.create(file, v.scope);

        struct Close
        {
            Scopes& s;
            ScopeId id;

            ~Close()
            {
                s.close(id);
            }
        } close{scopes_, inner};

        SuppressPublish sp_guard(*this);
        BoundTypes      bound(*this);
        auto bind_param = [&](std::size_t i, templates::Argument const& arg)
        {
            auto& p     = v.parameters[i];
            auto  token = tree.get(p.token);
            auto  name  = tree.identifier(p.token);
            if (arg.kind == templates::ArgKind::Type)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Type,
                     arg.type,
                     p.syntax,
                     file,
                     token.span.range.end()}
                ));
            }
            else if (arg.kind == templates::ArgKind::Meta)
            {
                bound.add(bind_reflection_nttp(
                    inner,
                    name,
                    p.syntax,
                    file,
                    token.span.range.end(),
                    arg
                ));
            }
            else if (types_.floating(arg.type))
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     types_.qualify(arg.type, CV::Const),
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     {},
                     {},
                     false,
                     arg.float_value}
                ));
            }
            else
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     types_.qualify(arg.type, CV::Const),
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     arg.value}
                ));
            }
        };
        for (std::size_t i = 0; i < args.size(); ++i)
        {
            bind_param(i, args[i]);
        }
        for (std::size_t i = args.size(); i < v.parameters.size(); ++i)
        {
            auto&               p = v.parameters[i];
            templates::Argument def;
            if (p.parameter.default_value)
            {
                def = *p.parameter.default_value;
            }
            else if (p.parameter.kind == templates::ArgKind::Type)
            {
                def = templates::Argument::type_arg(
                    type_id(tree, p.default_syntax, inner)
                );
            }
            else
            {
                def = value_argument(tree, p.default_syntax, inner);
            }
            args.push_back(def);
            bind_param(i, def);
        }
    }

    std::pair<TypeId, vm::Value> Session::evaluate_variable_template(
        SymbolId                         sym,
        std::vector<templates::Argument> args
    )
    {
        Depth guard(*this);
        sym     = canonical_variable_template(sym);
        auto& v = variable_templates_.at(sym);
        bool  has_pack =
            !v.parameters.empty() && v.parameters.back().parameter.pack;
        std::size_t fixed_count =
            has_pack ? v.parameters.size() - 1 : v.parameters.size();
        fill_variable_defaults(v, args);
        for (std::size_t i = 0; i < fixed_count; ++i)
        {
            auto& a = args[i];
            auto& p = v.parameters[i].parameter;
            if (a.kind != p.kind || !types_.owns(a.type))
            {
                fail(Error::Type, "variable template argument kind mismatch");
            }
            if (a.kind == templates::ArgKind::Type)
            {
                continue;
            }
            if (a.kind == templates::ArgKind::Meta)
            {
                (void)nttp_reflection(a);
                if (a.type != p.value_type)
                {
                    fail(Error::Type, "reflection parameter type mismatch");
                }
                continue;
            }
            if (types_.floating(p.value_type))
            {
                if (!types_.floating(a.type) || !a.float_value.valid())
                {
                    fail(
                        Error::Type,
                        "invalid floating variable template argument"
                    );
                }
                a = templates::Argument::float_arg(
                    types_.unqualify(p.value_type),
                    fp::cast(a.float_value, float_width(p.value_type))
                );
                continue;
            }
            auto source = types_.integral(a.type),
                 target = types_.integral(p.value_type);
            if (!source || !target || !a.value.valid()
                || a.value.format != source->format)
            {
                fail(Error::Type, "invalid variable template value argument");
            }
            auto value = a.value.cast(target->format);
            if (value.negative() != a.value.negative()
                || value.magnitude() != a.value.magnitude())
            {
                fail(Error::Type, "narrowing variable template argument");
            }
            a = templates::Argument::value_arg(p.value_type, value);
        }
        if (has_pack)
        {
            auto& pack_p = v.parameters.back().parameter;
            for (std::size_t i = fixed_count; i < args.size(); ++i)
            {
                auto& a = args[i];
                if (a.kind != pack_p.kind)
                {
                    fail(
                        Error::Type,
                        "variable template pack argument kind mismatch"
                    );
                }
                if (a.kind == templates::ArgKind::Type)
                {
                    if (!types_.owns(a.type))
                    {
                        fail(
                            Error::Type,
                            "variable template pack type mismatch"
                        );
                    }
                    continue;
                }
                if (a.kind == templates::ArgKind::Meta)
                {
                    (void)nttp_reflection(a);
                    if (a.type != pack_p.value_type)
                    {
                        fail(Error::Type, "reflection parameter type mismatch");
                    }
                    continue;
                }
                if (types_.floating(pack_p.value_type))
                {
                    if (!types_.floating(a.type) || !a.float_value.valid())
                    {
                        fail(
                            Error::Type,
                            "invalid floating variable template pack argument"
                        );
                    }
                    a = templates::Argument::float_arg(
                        types_.unqualify(pack_p.value_type),
                        fp::cast(a.float_value, float_width(pack_p.value_type))
                    );
                    continue;
                }
                auto source = types_.integral(a.type),
                     target = types_.integral(pack_p.value_type);
                if (!source || !target || !a.value.valid()
                    || a.value.format != source->format)
                {
                    fail(
                        Error::Type,
                        "invalid variable template pack value argument"
                    );
                }
                auto value = a.value.cast(target->format);
                if (value.negative() != a.value.negative()
                    || value.magnitude() != a.value.magnitude())
                {
                    fail(
                        Error::Type,
                        "narrowing variable template pack argument"
                    );
                }
                a = templates::Argument::value_arg(pack_p.value_type, value);
            }
        }
        VariableKey key{sym, std::move(args)};
        if (auto it = variable_template_cache_.find(key);
            it != variable_template_cache_.end())
        {
            return {v.type, it->second};
        }
        if (building_variable_specializations_.contains(key))
        {
            fail(Error::Cycle, "recursive variable template specialization");
        }
        // Reserve budget for in-flight specializations too, so nested work
        // cannot overcommit it.
        if (variable_template_cache_.size() >= opt_.templates.instances
            || building_variable_specializations_.size()
                   >= opt_.templates.instances
                          - variable_template_cache_.size())
        {
            fail(Error::Budget, "variable template specialization budget");
        }
        auto active = building_variable_specializations_.insert(key).first;

        struct Active
        {
            std::set<VariableKey>&          set;
            std::set<VariableKey>::iterator it;

            ~Active()
            {
                set.erase(it);
            }
        } pending{building_variable_specializations_, active};

        if (!v.specs.empty())
        {
            VariableTemplate::AstVarSpec const*           chosen_spec = nullptr;
            std::vector<std::vector<templates::Argument>> spec_args;
            for (auto& sp : v.specs)
            {
                if (auto matched = match_ast_class_spec(sp.match, key.second))
                {
                    if (sp.match.explicit_spec)
                    {
                        chosen_spec = &sp;
                        spec_args   = std::move(*matched);
                        break;
                    }
                    if (!chosen_spec)
                    {
                        chosen_spec = &sp;
                        spec_args   = std::move(*matched);
                        continue;
                    }
                    auto has_tc = [](AstClassSpec const& s)
                    {
                        return bool(s.requires_clause)
                               || std::ranges::any_of(
                                   s.params,
                                   [](AstTemplateParam const& p)
                                   {
                                       return bool(p.type_constraint);
                                   }
                               );
                    };
                    if (!has_tc(chosen_spec->match) && has_tc(sp.match))
                    {
                        chosen_spec = &sp;
                        spec_args   = std::move(*matched);
                    }
                }
            }
            if (chosen_spec)
            {
                auto sfile = chosen_spec->match.file;
                Tree stree(*graph_, sfile, opt_.max_region_nodes);
                auto sinner = scopes_.create(sfile, chosen_spec->match.scope);

                struct CloseS
                {
                    Scopes& s;
                    ScopeId id;

                    ~CloseS()
                    {
                        s.close(id);
                    }
                } close_s{scopes_, sinner};

                Probe                    sprobe(*this);
                BoundTypes               sbound(*this);
                PackBindings             spacks(*this);
                TypeTemplateBindings     sttb(*this);
                VariableTemplateBindings svtb(*this);
                ConceptBindings          scb(*this);
                for (std::size_t i = 0; i < chosen_spec->match.params.size();
                     ++i)
                {
                    auto& sp = chosen_spec->match.params[i];
                    if (sp.pack)
                    {
                        auto dep =
                            sp.kind == templates::ArgKind::Type
                                ? types_.nominal(TypeKind::Dependent, sp.syntax)
                                : types_.builtin(Builtin::ULongLong);
                        auto nk   = sp.kind == templates::ArgKind::Type
                                        ? NameKind::Type
                                    : sp.kind == templates::ArgKind::Template
                                        ? NameKind::Template
                                        : NameKind::Variable;
                        auto psym = scopes_.declare(
                            sinner,
                            {sp.name, nk, dep, sp.syntax, sfile, 0}
                        );
                        spacks.add(psym, spec_args[i]);
                    }
                    else if (!spec_args[i].empty())
                    {
                        bind_ast_template_arg(
                            sinner,
                            sp,
                            spec_args[i].front(),
                            sfile,
                            sbound,
                            sttb,
                            svtb,
                            scb
                        );
                    }
                }
                TypeId rty = v.type;
                if (chosen_spec->type_spec)
                {
                    try
                    {
                        auto ps =
                            specifiers(stree, chosen_spec->type_spec, sinner);
                        if (ps.type && !ps.automatic)
                        {
                            rty = types_.qualify(ps.type, CV::Const);
                        }
                    }
                    catch (...)
                    {}
                }
                Builder sb(opt_.lowering);
                sb.immediate_context = true;
                FullExpression sfull(*this, sb);
                auto           sx =
                    expression(stree, chosen_spec->expression, sinner, sb);
                auto sreg = converted(sb, sx, rty);
                sfull.finish();
                auto sres = evaluate(std::move(sb), sreg);
                if (sres.status != Status::Valid)
                {
                    fail(sres.error, sres.message.c_str());
                }
                variable_template_cache_.emplace(std::move(key), sres.value);
                return {rty, sres.value};
            }
        }
        auto file = graph_->info(v.origin).file;
        Tree tree(*graph_, file, opt_.max_region_nodes);
        auto inner = scopes_.create(file, v.scope);

        struct Close
        {
            Scopes& s;
            ScopeId id;

            ~Close()
            {
                s.close(id);
            }
        } close{scopes_, inner};

        SuppressPublish sp_guard(*this);
        BoundTypes      bound(*this);
        PackBindings    packs(*this);
        for (std::size_t i = 0; i < fixed_count; ++i)
        {
            auto& p     = v.parameters[i];
            auto& arg   = key.second[i];
            auto  token = tree.get(p.token);
            auto  name  = tree.identifier(p.token);
            if (arg.kind == templates::ArgKind::Type)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Type,
                     arg.type,
                     p.syntax,
                     file,
                     token.span.range.end()}
                ));
            }
            else if (arg.kind == templates::ArgKind::Meta)
            {
                bound.add(bind_reflection_nttp(
                    inner,
                    name,
                    p.syntax,
                    file,
                    token.span.range.end(),
                    arg
                ));
            }
            else if (types_.floating(arg.type))
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     types_.qualify(arg.type, CV::Const),
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     {},
                     {},
                     false,
                     arg.float_value}
                ));
            }
            else
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     arg.type,
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     arg.value}
                ));
            }
        }
        if (has_pack)
        {
            auto& p        = v.parameters.back();
            auto  token    = tree.get(p.token);
            auto  name     = tree.identifier(p.token);
            auto  dep_kind = p.parameter.kind == templates::ArgKind::Type
                                 ? NameKind::Type
                                 : NameKind::Variable;
            auto  sym_pack = scopes_.declare(
                inner,
                {name,
                 dep_kind,
                 types_.nominal(TypeKind::Dependent, p.syntax),
                 p.syntax,
                 file,
                 token.span.range.end()}
            );
            bound.add(sym_pack);
            packs.add(
                sym_pack,
                std::span<templates::Argument const>(key.second)
                    .subspan(fixed_count)
            );
        }
        Builder b(opt_.lowering);
        b.immediate_context = true;
        FullExpression full(*this, b);
        auto           x   = expression(tree, v.expression, inner, b);
        auto           reg = converted(b, x, v.type);
        full.finish();
        auto result = evaluate(std::move(b), reg);
        if (result.status != Status::Valid)
        {
            fail(result.error, result.message.c_str());
        }
        if (auto fmt = types_.integral(v.type))
        {
            auto value = std::get_if<Integer>(&result.value);
            if (!value || !value->valid() || value->format != fmt->format)
            {
                fail(
                    Error::Conflict,
                    "variable template integer result format mismatch"
                );
            }
        }
        else
        {
            auto value = std::get_if<Floating>(&result.value);
            if (!value || !value->valid()
                || value->width != float_width(v.type))
            {
                fail(
                    Error::Conflict,
                    "variable template floating result format mismatch"
                );
            }
        }
        variable_template_cache_.emplace(std::move(key), result.value);
        return {v.type, result.value};
    }

    Session::EvalExpr Session::instantiate_ast_variable(
        SymbolId                         sym,
        std::vector<templates::Argument> args,
        Builder&                         b
    )
    {
        Depth guard(*this);
        sym     = canonical_variable_template(sym);
        auto& v = variable_templates_.at(sym);
        bool  has_pack =
            !v.parameters.empty() && v.parameters.back().parameter.pack;
        std::size_t fixed_count =
            has_pack ? v.parameters.size() - 1 : v.parameters.size();
        fill_variable_defaults(v, args);
        auto            file = graph_->info(v.origin).file;
        Tree            tree(*graph_, file, opt_.max_region_nodes);
        SuppressPublish sp_guard(*this);
        auto            inner = scopes_.create(file, v.scope);

        struct Close
        {
            Scopes& s;
            ScopeId id;

            ~Close()
            {
                s.close(id);
            }
        } close{scopes_, inner};

        BoundTypes   bound(*this);
        PackBindings packs(*this);
        for (std::size_t i = 0; i < fixed_count; ++i)
        {
            auto& p     = v.parameters[i];
            auto& arg   = args[i];
            auto  token = tree.get(p.token);
            auto  name  = tree.identifier(p.token);
            if (arg.kind == templates::ArgKind::Type)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Type,
                     arg.type,
                     p.syntax,
                     file,
                     token.span.range.end()}
                ));
            }
            else if (arg.kind == templates::ArgKind::Meta)
            {
                bound.add(bind_reflection_nttp(
                    inner,
                    name,
                    p.syntax,
                    file,
                    token.span.range.end(),
                    arg
                ));
            }
            else
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     types_.qualify(arg.type, CV::Const),
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     arg.value}
                ));
            }
        }
        if (has_pack)
        {
            auto& p        = v.parameters.back();
            auto  token    = tree.get(p.token);
            auto  name     = tree.identifier(p.token);
            auto  sym_pack = scopes_.declare(
                inner,
                {name,
                 NameKind::Type,
                 types_.nominal(TypeKind::Dependent, p.syntax),
                 p.syntax,
                 file,
                 token.span.range.end()}
            );
            bound.add(sym_pack);
            packs.add(
                sym_pack,
                std::span<templates::Argument const>(args).subspan(fixed_count)
            );
        }
        auto sp = specifiers(tree, v.type_spec, inner);
        if (!sp.type)
        {
            fail(Error::Type, "variable template specialization missing type");
        }
        TypeId conc_type =
            types_.qualify(sp.type, v.is_constexpr ? CV::Const : sp.cv);
        auto init = initializer_expression(
            tree,
            v.init_node,
            types_.get(conc_type).kind == TypeKind::Record
        );
        if (types_.record(conc_type))
        {
            if (init.list
                && (!init.expression
                    || list_elements(tree, init.expression).empty()))
            {
                // Zero-initialized record variable template (e.g. `template
                // <typename T> inline const Wrapper<T> kAnchor{};`)
                if (b.immediate_context)
                {
                    auto obj = allocate_object(b, conc_type);
                    // For static-storage anchor variable templates (e.g.
                    // `inline const Wrapper<T> kAnchor{};`) whose fields have
                    // non-trivial/non-constexpr ctors/dtors (like
                    // `std::string`/`std::vector`), only the subobject
                    // layout/address is needed at compile time; skip runtime
                    // ctor/dtor calls.
                    auto is_trivial_rec = [&](auto&& self, TypeId t) -> bool
                    {
                        t = types_.unqualify(t);
                        while (types_.get(t).kind == TypeKind::Array)
                        {
                            t = types_.get(t).element;
                        }
                        auto* r = types_.record(t);
                        if (!r)
                        {
                            return true;
                        }
                        if (r->traits.user_constructor
                            || r->traits.user_destructor)
                        {
                            return false;
                        }
                        for (auto& bs : r->bases)
                        {
                            if (!self(self, bs.type))
                            {
                                return false;
                            }
                        }
                        for (auto& m : r->members)
                        {
                            if (!self(self, m.type))
                            {
                                return false;
                            }
                        }
                        return true;
                    };
                    if (is_trivial_rec(is_trivial_rec, conc_type))
                    {
                        initialize_object(tree, obj, {}, inner, b, true);
                        if (!b.object_scopes.empty())
                        {
                            b.object_scopes.back().emplace_back(obj, true);
                        }
                    }
                    return object_expr(b, obj, conc_type, Category::LValue);
                }
                VariableKey key{sym, args};
                if (auto it = ast_variable_instances_.find(key);
                    it != ast_variable_instances_.end())
                {
                    return symbol_expression(it->second, b);
                }
                (void)ensure_complete_record(conc_type);
                auto lay      = object_layout(types_, conc_type);
                auto inst_sym = scopes_.declare(
                    v.scope,
                    {scopes_.get(sym).name + "$"
                         + std::to_string(ast_variable_instances_.size()),
                     NameKind::Variable,
                     conc_type,
                     v.origin,
                     file,
                     0}
                );
                GlobalVar gv;
                gv.symbol = inst_sym;
                gv.name   = scopes_.get(inst_sym).name;
                gv.type   = conc_type;
                gv.size   = lay.size;
                gv.align =
                    std::uint32_t(std::max<std::uint64_t>(1, lay.alignment));
                gv.read_only        = true;
                gv.internal_linkage = true;
                gv.defined          = true;
                gv.bytes.assign(std::size_t(lay.size), 0);
                auto gid = std::uint32_t(globals_.size());
                globals_.push_back(std::move(gv));
                global_var_ids_.emplace(inst_sym, gid);
                ast_variable_instances_.emplace(std::move(key), inst_sym);
                return symbol_expression(inst_sym, b);
            }

            // Expression-initialized constexpr record variable template (e.g.
            // `kFieldName<T, I> = field_name<T, I>()`)
            struct ImmGuard
            {
                Builder& b;
                bool     old;

                ~ImmGuard()
                {
                    b.immediate_context = old;
                }
            } imm{b, b.immediate_context};

            if (v.is_constexpr)
            {
                b.immediate_context = true;
            }
            auto val = expression(
                tree,
                init.expression ? init.expression : v.expression,
                inner,
                b
            );
            if (types_.unqualify(val.expr.type) == types_.unqualify(conc_type)
                && val.object != vm::invalid)
            {
                return object_expr(b, val.object, conc_type, Category::LValue);
            }
            auto obj = temporary_object(b, conc_type);
            initialize_object(tree, obj, init, inner, b);
            b.temporaries.push_back(obj);
            return object_expr(b, obj, conc_type, Category::LValue);
        }

        struct ImmGuard
        {
            Builder& b;
            bool     old;

            ~ImmGuard()
            {
                b.immediate_context = old;
            }
        } imm{b, b.immediate_context};

        if (v.is_constexpr)
        {
            b.immediate_context = true;
        }
        auto val = expression(
            tree,
            init.expression ? init.expression : v.expression,
            inner,
            b
        );
        return {{conc_type, Category::LValue}, converted(b, val, conc_type)};
    }

    bool Session::evaluate_concept(
        SymbolId                         sym,
        std::vector<templates::Argument> args
    )
    {
        Depth guard(*this);
        sym     = canonical_concept(sym);
        auto& c = concepts_.at(sym);
        bool  has_pack =
            !c.parameters.empty() && c.parameters.back().parameter.pack;
        std::size_t fixed_count =
            has_pack ? c.parameters.size() - 1 : c.parameters.size();
        bool has_deferred_defaults = false;
        if (!has_pack)
        {
            if (args.size() > c.parameters.size())
            {
                fail(Error::Type, "concept argument arity");
            }
            for (std::size_t i = args.size(); i < c.parameters.size(); ++i)
            {
                auto& p = c.parameters[i];
                if (p.parameter.default_value && !has_deferred_defaults)
                {
                    args.push_back(*p.parameter.default_value);
                }
                else if (p.default_syntax)
                {
                    has_deferred_defaults = true;
                }
                else
                {
                    fail(Error::Type, "missing concept argument");
                }
            }
        }
        else if (args.size() < fixed_count)
        {
            fail(Error::Type, "missing concept arity");
        }
        for (std::size_t i = 0; i < std::min(fixed_count, args.size()); ++i)
        {
            auto& p = c.parameters[i].parameter;
            auto& a = args[i];
            if (a.kind != p.kind)
            {
                fail(Error::Type, "concept argument kind mismatch");
            }
            if (c.parameters[i].concept_template)
            {
                (void)unary_concept_argument(a);
            }
            if (c.parameters[i].variable_template)
            {
                (void)unary_variable_template_argument(a);
            }
            if (a.kind == templates::ArgKind::Meta)
            {
                (void)nttp_reflection(a);
                if (a.type != p.value_type)
                {
                    fail(Error::Type, "reflection parameter type mismatch");
                }
            }
            if (a.kind == templates::ArgKind::Value)
            {
                auto cv = convert(types_, {a.type}, p.value_type);
                require(cv.status, Error::Conversion);
                auto fmt = types_.integral(p.value_type);
                if (!fmt)
                {
                    fail(Error::Unsupported, "nonintegral concept NTTP");
                }
                auto v = a.value.cast(fmt->format);
                if (v.negative() != a.value.negative()
                    || v.magnitude() != a.value.magnitude())
                {
                    fail(Error::Type, "narrowing concept NTTP conversion");
                }
                a = templates::Argument::value_arg(p.value_type, v);
            }
        }
        if (!has_deferred_defaults)
        {
            auto key = std::pair{sym, args};
            if (auto it = concept_cache_.find(key); it != concept_cache_.end())
            {
                return it->second;
            }
        }
        if (concept_cache_.size() >= opt_.templates.instances)
        {
            fail(Error::Budget, "concept specialization budget");
        }
        auto file = graph_->info(c.origin).file;
        Tree tree(*graph_, file, opt_.max_region_nodes);
        auto inner = scopes_.create(file, c.scope);

        struct Close
        {
            Scopes& s;
            ScopeId id;

            ~Close()
            {
                s.close(id);
            }
        } close{scopes_, inner};

        Probe                    probe(*this);
        BoundTypes               bound(*this);
        PackBindings             pack_bindings(*this);
        ConceptBindings          concept_bindings(*this);
        VariableTemplateBindings variable_bindings(*this);
        for (std::size_t i = 0; i < fixed_count; ++i)
        {
            auto& p = c.parameters[i];
            if (i >= args.size())
            {
                if (p.parameter.default_value)
                {
                    args.push_back(*p.parameter.default_value);
                }
                else if (p.default_syntax)
                {
                    args.push_back(
                        templates::Argument::type_arg(
                            type_id(tree, p.default_syntax, inner)
                        )
                    );
                }
                else
                {
                    fail(Error::Type, "missing concept argument");
                }
            }
            auto a     = args[i];
            auto token = tree.get(p.token);
            auto name  = tree.identifier(p.token);
            if (a.kind == templates::ArgKind::Type)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Type,
                     a.type,
                     p.syntax,
                     file,
                     token.span.range.end()}
                ));
            }
            else if (p.concept_template)
            {
                auto local = scopes_.declare(
                    inner,
                    {name,
                     NameKind::Concept,
                     types_.builtin(Builtin::Bool),
                     p.syntax,
                     file,
                     token.span.range.end()}
                );
                concept_bindings.add(local, a);
                bound.add(local);
            }
            else if (p.variable_template)
            {
                auto local = scopes_.declare(
                    inner,
                    {name,
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, p.syntax),
                     p.syntax,
                     file,
                     token.span.range.end()}
                );
                variable_bindings.add(local, a);
                bound.add(local);
            }
            else if (a.kind == templates::ArgKind::Meta)
            {
                bound.add(bind_reflection_nttp(
                    inner,
                    name,
                    p.syntax,
                    file,
                    token.span.range.end(),
                    a
                ));
            }
            else if (a.kind == templates::ArgKind::Value)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     a.type,
                     p.syntax,
                     file,
                     token.span.range.end(),
                     {},
                     false,
                     a.value}
                ));
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "unsupported concept template argument kind"
                );
            }
        }
        auto key = std::pair{sym, args};
        if (has_deferred_defaults)
        {
            if (auto it = concept_cache_.find(key); it != concept_cache_.end())
            {
                return it->second;
            }
        }
        if (has_pack)
        {
            auto& p     = c.parameters.back();
            auto  token = tree.get(p.token);
            auto  name  = tree.identifier(p.token);
            auto  psym  = scopes_.declare(
                inner,
                {name,
                 NameKind::Type,
                 types_.nominal(TypeKind::Dependent, p.syntax),
                 p.syntax,
                 file,
                 token.span.range.end()}
            );
            bound.add(psym);
            pack_bindings.add(
                psym,
                std::span<templates::Argument const>(args).subspan(fixed_count)
            );
        }
        auto result = satisfies_constraint(tree, c.expression, inner);
        concept_cache_.emplace(std::move(key), result);
        return result;
    }

    bool Session::unary_overload_pattern(FunctionTemplate const& t)
    {
        if (t.parameters.size() != 1 || t.parameters[0].parameter.pack
            || t.parameters[0].parameter.kind != templates::ArgKind::Type
            || t.parameters[0].parameter.default_value
            || t.pattern.parameters.size() != 1)
        {
            return false;
        }
        auto& sig = types_.get(t.pattern.type);
        auto& p   = types_.get(sig.parameters[0]);
        if (p.kind != TypeKind::Dependent || p.entity != t.parameters[0].syntax
            || p.cv != CV::None)
        {
            return false;
        }
        auto& ret = types_.get(sig.element);
        return (ret.kind == TypeKind::Dependent && ret.entity == p.entity
                && ret.cv == CV::None)
               || ret.kind == TypeKind::Builtin;
    }

    std::uint32_t Session::normalize_constraint(
        Tree&                        tree,
        NodeId                       n,
        ScopeId                      scope,
        std::string_view             param,
        std::vector<ConstraintNode>& nodes
    )
    {
        Depth guard(*this);
        n      = constraint_core(tree, n);
        auto s = tree.get(n).symbol;
        auto k = tree.kids(n);
        if ((s == "logical-and-expression" || s == "logical-or-expression"
             || s == "constraint-logical-and-expression"
             || s == "constraint-logical-or-expression")
            && k.size() == 3)
        {
            auto left  = normalize_constraint(tree, k[0], scope, param, nodes),
                 right = normalize_constraint(tree, k[2], scope, param, nodes);
            auto op    = tree.spelling(k[1]);
            if (op != "&&" && op != "||")
            {
                fail(Error::Conflict, "constraint logical connective");
            }
            return add_constraint(
                nodes,
                {op == "&&" ? ConstraintOp::And : ConstraintOp::Or, left, right}
            );
        }
        if (s == "id-expression" || s == "unqualified-id")
        {
            auto ids = tree.collect(n, "simple-template-id", 2);
            if (!ids.empty())
            {
                if (ids.size() != 1
                    || tree.get(ids.front()).span.range
                           != tree.get(n).span.range)
                {
                    fail(
                        Error::Unsupported,
                        "qualified/nested concept mapping in subsumption"
                    );
                }
                auto id = ids.front();
                auto token =
                    tree.simple_identifier(tree.direct(id, "template-name"));
                auto sym = single_name(tree, token, scope);
                if (!concepts_.contains(sym))
                {
                    fail(Error::Unsupported, "non-concept template constraint");
                }
                auto& c = concepts_.at(sym);
                if (c.parameters.size() != 1
                    || c.parameters[0].parameter.kind
                           != templates::ArgKind::Type)
                {
                    fail(
                        Error::Unsupported,
                        "subsumption needs multi-parameter concept mapping"
                    );
                }
                auto args = tree.direct(id, "template-argument-list");
                if (!args)
                {
                    fail(
                        Error::Unsupported,
                        "subsumption needs explicit identity mapping"
                    );
                }
                auto ts = tree.tokens(args, 2);
                if (ts.size() != 1 || tree.get(ts[0]).token != Token::Identifier
                    || tree.identifier(ts[0]) != param)
                {
                    fail(
                        Error::Unsupported,
                        "subsumption currently requires identity "
                        "type-parameter mapping"
                    );
                }
                Tree body(
                    *graph_,
                    graph_->info(c.origin).file,
                    opt_.max_region_nodes
                );
                return normalize_constraint(
                    body,
                    c.expression,
                    c.scope,
                    body.identifier(c.parameters[0].token),
                    nodes
                );
            }
        }
        // With only the one identity mapping, the source expression ID is
        // a sufficient atom identity. Nontrivial mappings are rejected.
        return add_constraint(nodes, {ConstraintOp::Atom, 0, 0, n.slot});
    }

    std::optional<std::uint32_t> Session::normalize_associated(
        FunctionTemplate const&      t,
        std::vector<ConstraintNode>& nodes
    )
    {
        Tree tree(*graph_, graph_->info(t.origin).file, opt_.max_region_nodes);
        auto name = tree.identifier(t.parameters[0].token);
        std::optional<std::uint32_t> root;
        if (auto sym = t.parameters[0].concept_constraint)
        {
            auto& c = concepts_.at(sym);
            Tree  body(
                *graph_,
                graph_->info(c.origin).file,
                opt_.max_region_nodes
            );
            root = normalize_constraint(
                body,
                c.expression,
                c.scope,
                body.identifier(c.parameters[0].token),
                nodes
            );
        }
        for (auto clause : {t.head_constraint, t.tail_constraint})
        {
            if (clause)
            {
                auto r =
                    normalize_constraint(tree, clause, t.scope, name, nodes);
                root =
                    root ? add_constraint(nodes, {ConstraintOp::And, *root, r})
                         : r;
            }
        }
        return root;
    }

    bool Session::probe_unary_candidate(SymbolId primary, TypeId arg)
    {
        auto& t = function_templates_.at(primary);
        Tree  tree(*graph_, graph_->info(t.origin).file, opt_.max_region_nodes);
        auto  file  = tree.get(t.origin).span.file;
        auto  inner = scopes_.create(file, t.scope);

        struct Close
        {
            Scopes& s;
            ScopeId id;

            ~Close()
            {
                s.close(id);
            }
        } close{scopes_, inner};

        auto&      p = t.parameters[0];
        BoundTypes bound(*this);
        bound.add(scopes_.declare(
            inner,
            {tree.identifier(p.token),
             NameKind::Type,
             arg,
             p.syntax,
             file,
             tree.get(p.token).span.range.end()}
        ));
        Probe probe(*this);
        return (!p.concept_constraint
                || evaluate_concept(
                    p.concept_constraint,
                    {templates::Argument::type_arg(arg)}
                ))
               && (!t.head_constraint
                   || satisfies_constraint(tree, t.head_constraint, inner))
               && (!t.tail_constraint
                   || satisfies_constraint(tree, t.tail_constraint, inner));
    }

    SymbolId Session::select_constrained_overload(
        std::span<SymbolId const>            set,
        std::span<Expr const>                args,
        std::span<templates::Argument const> explicit_args
    )
    {
        if (args.size() != 1 || explicit_args.size() > 1)
        {
            fail(Error::Unsupported, "overload deduction outside unary subset");
        }
        auto arg = decay(types_, args[0].type);
        if (!explicit_args.empty())
        {
            if (explicit_args[0].kind != templates::ArgKind::Type)
            {
                fail(
                    Error::NoCandidate,
                    "function template expects a type argument"
                );
            }
            arg = explicit_args[0].type;
        }
        if (types_.is_void(arg) || types_.reference(arg)
            || types_.get(arg).kind == TypeKind::Array
            || types_.get(arg).kind == TypeKind::Function)
        {
            fail(
                Error::Unsupported,
                "overload argument adjustment outside unary subset"
            );
        }
        require(
            convert(types_, args[0], types_.unqualify(arg)).status,
            Error::NoCandidate
        );
        std::vector<ConstraintNode> nodes;

        struct V
        {
            SymbolId                     id;
            std::optional<std::uint32_t> root;
        };

        std::vector<V> viable;
        for (auto id : set)
        {
            if (!function_templates_.contains(id)
                || !unary_overload_pattern(function_templates_.at(id)))
            {
                fail(
                    Error::Unsupported,
                    "mixed or structurally distinct function overloads need "
                    "full partial ordering"
                );
            }
            auto root = normalize_associated(function_templates_.at(id), nodes);
            if (probe_unary_candidate(id, arg))
            {
                viable.push_back({id, root});
            }
        }
        if (viable.empty())
        {
            fail(Error::NoCandidate, "no satisfied constrained overload");
        }
        auto better = [&](V const& a, V const& b)
        {
            if (!a.root)
            {
                return false;
            }
            if (!b.root)
            {
                return true;
            }
            return constraint_subsumes(
                       nodes,
                       *a.root,
                       *b.root,
                       opt_.max_region_nodes
                   )
                   && !constraint_subsumes(
                       nodes,
                       *b.root,
                       *a.root,
                       opt_.max_region_nodes
                   );
        };
        if (viable.size() > opt_.scopes.lookup_results)
        {
            fail(Error::Budget, "constraint overload budget");
        }
        std::size_t winner = 0;
        for (std::size_t i = 1; i < viable.size(); ++i)
        {
            if (better(viable[i], viable[winner]))
            {
                winner = i;
            }
        }
        for (std::size_t i = 0; i < viable.size(); ++i)
        {
            if (i != winner && !better(viable[winner], viable[i]))
            {
                fail(Error::Ambiguous, "ambiguous constrained overloads");
            }
        }
        return viable[winner].id;
    }

    bool Session::has_template_slot(
        FunctionTemplate const& t,
        TypeId                  id,
        std::size_t             explicit_count
    )
    {
        Depth d(*this);
        auto& x = types_.get(id);
        if (x.kind == TypeKind::Dependent)
        {
            auto i = t.type_slots.find(x.entity);
            return i != t.type_slots.end() && i->second >= explicit_count;
        }
        if (x.element && has_template_slot(t, x.element, explicit_count))
        {
            return true;
        }
        for (auto p : x.parameters)
        {
            if (has_template_slot(t, p, explicit_count))
            {
                return true;
            }
        }
        return false;
    }

    void Session::deduce_function_parameter(
        FunctionTemplate const&                       t,
        TypeId                                        pattern,
        TypeId                                        actual,
        std::span<std::optional<templates::Argument>> args,
        std::size_t                                   explicit_count
    )
    {
        Depth d(*this);
        auto& p = types_.get(pattern);
        auto& a = types_.get(actual);
        if (p.kind == TypeKind::Dependent)
        {
            auto i = t.type_slots.find(p.entity);
            if (i == t.type_slots.end())
            {
                fail(Error::Unsupported, "external dependent type");
            }
            if (i->second < explicit_count)
            {
                return;
            }
            auto value = types_.qualify(
                types_.unqualify(actual),
                CV(unsigned(a.cv) & ~unsigned(p.cv))
            );
            auto  deduced = templates::Argument::type_arg(value);
            auto& slot    = args[i->second];
            if (slot && *slot != deduced)
            {
                fail(
                    Error::Substitution,
                    "inconsistent deduced template argument"
                );
            }
            slot = deduced;
            return;
        }
        if (!has_template_slot(t, pattern, explicit_count))
        {
            return;
        }
        if (p.kind == TypeKind::Pointer)
        {
            if (a.kind != TypeKind::Pointer)
            {
                fail(
                    Error::Substitution,
                    "pointer template deduction mismatch"
                );
            }
            deduce_function_parameter(
                t,
                p.element,
                a.element,
                args,
                explicit_count
            );
            return;
        }
        fail(Error::Unsupported, "template deduction pattern not lowered");
    }

    std::vector<templates::Argument> Session::explicit_template_arguments(
        Tree&   tree,
        NodeId  n,
        ScopeId scope
    )
    {
        std::vector<templates::Argument> args;
        auto list   = tree.direct(n, "template-argument-list");
        auto append = [&](templates::Argument a)
        {
            if (args.size() >= opt_.templates.arguments)
            {
                fail(Error::Budget, "expanded template argument budget");
            }
            args.push_back(a);
        };
        auto eval_single = [&](NodeId arg, ScopeId sc)
        {
            if (auto type = tree.direct(arg, "type-id"))
            {
                append(templates::Argument::type_arg(type_id(tree, type, sc)));
            }
            else if (auto expr = tree.direct(arg, "constant-expression"))
            {
                append(value_argument(tree, expr, sc));
            }
            else if (auto bare = tree.direct(arg, "template-argument-name"))
            {
                auto id = unique_syntax(tree, bare, sc);
                if (active_packs_.contains(id))
                {
                    fail(Error::Type, "unexpanded template argument pack");
                }
                auto& decl = scopes_.get(id);
                if (decl.kind == NameKind::Type)
                {
                    append(templates::Argument::type_arg(decl.type));
                }
                else if (decl.kind == NameKind::Variable && decl.constant)
                {
                    append(
                        templates::Argument::value_arg(
                            types_.unqualify(decl.type),
                            *decl.constant
                        )
                    );
                }
                else if (
                    decl.kind == NameKind::Variable
                    && reflection_constants_.contains(id)
                )
                {
                    append(
                        templates::Argument::meta_arg(
                            types_.meta_info(),
                            intern_reflection(reflection_constants_.at(id))
                        )
                    );
                }
                else if (
                    unary_alias_templates_.contains(id)
                    || record_templates_.contains(id)
                    || ast_class_templates_.contains(id)
                    || ast_alias_templates_.contains(id)
                    || bound_type_templates_.contains(id)
                )
                {
                    auto cid = canonical_type_template(id);
                    append(
                        templates::Argument::template_arg(template_ids_.at(cid))
                    );
                    publish(
                        bare,
                        st::Field(st::Facet::Binding),
                        st::Value::node(decl.syntax)
                    );
                }
                else if (
                    variable_templates_.contains(
                        canonical_variable_template(id)
                    )
                )
                {
                    append(variable_template_argument(id));
                    publish(
                        bare,
                        st::Field(st::Facet::Binding),
                        st::Value::node(decl.syntax)
                    );
                }
                else if (decl.kind == NameKind::Concept)
                {
                    append(concept_argument(id));
                    publish(
                        bare,
                        st::Field(st::Facet::Binding),
                        st::Value::node(decl.syntax)
                    );
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "unresolved bare template argument"
                    );
                }
            }
            else
            {
                fail(Error::Unsupported, "template argument form not lowered");
            }
        };
        if (list)
        {
            for (auto [arg, expand] : argument_items(
                     tree,
                     list,
                     "template-argument-list",
                     "template-argument"
                 ))
            {
                if (expand)
                {
                    if (auto pack = direct_pack_symbol(tree, arg, scope);
                        pack && active_packs_.contains(*pack))
                    {
                        for (auto a : active_packs_.at(*pack))
                        {
                            append(a);
                        }
                        continue;
                    }
                    std::vector<SymbolId> tpacks;
                    std::set<SymbolId>    tseen;
                    auto ts = tree.tokens(arg, opt_.max_region_nodes);
                    for (std::size_t ti = 0; ti < ts.size(); ++ti)
                    {
                        if (tree.get(ts[ti]).token != Token::Identifier)
                        {
                            continue;
                        }
                        if (ti >= 3 && tree.spelling(ts[ti - 3]) == "sizeof"
                            && tree.get(ts[ti - 2]).token == Token::Ellipsis
                            && tree.spelling(ts[ti - 1]) == "(")
                        {
                            continue;
                        }
                        if (ti + 2 < ts.size()
                            && tree.get(ts[ti + 1]).token == Token::Ellipsis
                            && tree.spelling(ts[ti + 2]) == "[")
                        {
                            continue;
                        }
                        auto r = lookup(
                            scope,
                            tree.identifier(ts[ti]),
                            tree.get(ts[ti]).span.range.begin
                        );
                        if (r.status == Status::Valid && r.symbols.size() == 1
                            && active_packs_.contains(r.symbols.front())
                            && tseen.insert(r.symbols.front()).second)
                        {
                            tpacks.push_back(r.symbols.front());
                        }
                    }
                    if (tpacks.empty())
                    {
                        fail(
                            Error::Unsupported,
                            "only direct canonical template argument pack "
                            "expansion is lowered"
                        );
                    }
                    std::size_t cnt = pack_size(tpacks.front());
                    for (auto psym : tpacks)
                    {
                        if (pack_size(psym) != cnt)
                        {
                            fail(
                                Error::Type,
                                "mismatched pack lengths in template argument "
                                "expansion"
                            );
                        }
                    }
                    auto file = tree.get(arg).span.file;
                    for (std::size_t idx = 0; idx < cnt; ++idx)
                    {
                        std::optional<SuppressPublish> pack_sp;
                        if (idx > 0)
                        {
                            pack_sp.emplace(*this);
                        }
                        auto step_scope = scopes_.create(file, scope);

                        struct CloseTStep
                        {
                            Scopes& s;
                            ScopeId id;

                            ~CloseTStep()
                            {
                                s.close(id);
                            }
                        } close_tstep{scopes_, step_scope};

                        BoundTypes tbound(*this);
                        for (auto psym : tpacks)
                        {
                            auto& pd = scopes_.get(psym);
                            auto& a  = active_packs_.at(psym)[idx];
                            if (a.kind == templates::ArgKind::Type)
                            {
                                tbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Type,
                                     a.type,
                                     pd.syntax,
                                     file,
                                     0}
                                ));
                            }
                            else if (a.kind == templates::ArgKind::Value)
                            {
                                tbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Variable,
                                     types_.qualify(a.type, CV::Const),
                                     pd.syntax,
                                     file,
                                     0,
                                     {},
                                     false,
                                     a.value}
                                ));
                            }
                            else if (a.kind == templates::ArgKind::Meta)
                            {
                                tbound.add(bind_reflection_nttp(
                                    step_scope,
                                    pd.name,
                                    pd.syntax,
                                    file,
                                    0,
                                    a
                                ));
                            }
                        }
                        eval_single(arg, step_scope);
                    }
                    continue;
                }
                eval_single(arg, scope);
            }
        }
        return args;
    }

    std::vector<templates::Argument> Session::deduce_ast_template_args(
        AstFunctionTemplate const&           t,
        std::span<Expr const>                values,
        std::span<templates::Argument const> explicit_args
    )
    {
        Tree        tree(*graph_, t.file, opt_.max_region_nodes);
        bool        has_pack = !t.params.empty() && t.params.back().pack;
        std::size_t fixed    = t.params.size() - std::size_t(has_pack);
        std::vector<std::optional<templates::Argument>> slots(fixed);
        std::size_t supplied = std::min(fixed, explicit_args.size());
        for (std::size_t i = 0; i < supplied; ++i)
        {
            slots[i] = explicit_args[i];
        }
        NodeId dn = tree.direct(t.syntax, "declarator");
        if (!dn)
        {
            if (auto il = tree.direct(t.syntax, "init-declarator-list"))
            {
                auto items = tree.collect(il, "init-declarator", 2);
                if (!items.empty())
                {
                    dn = tree.direct(items[0], "declarator");
                }
            }
        }
        auto pqs = dn ? tree.collect(dn, "parameters-and-qualifiers", 4)
                      : std::vector<NodeId>{};
        auto pclause_root =
            !pqs.empty()
                ? pqs.front()
                : tree.direct(t.syntax, "parameter-declaration-clause");
        auto pclauses = pclause_root ? tree.collect(
                                           pclause_root,
                                           "parameter-declaration",
                                           opt_.templates.arguments
                                       )
                                     : std::vector<NodeId>{};
        if (pclauses.empty() && values.size() == 1)
        {
            if (auto ctid = dn ? tree.collect(dn, "conversion-type-id", 2)
                               : std::vector<NodeId>{};
                !ctid.empty())
            {
                pclauses.push_back(ctid.front());
            }
            else if (auto rspec = tree.direct(t.syntax, "decl-specifier-seq"))
            {
                pclauses.push_back(rspec);
            }
        }
        std::vector<templates::Argument> pack_args;
        if (has_pack && explicit_args.size() > fixed)
        {
            pack_args.assign(
                explicit_args.begin() + fixed,
                explicit_args.end()
            );
        }
        std::map<std::string, std::size_t> tparam_idx, vparam_idx;
        for (std::size_t i = 0; i < fixed; ++i)
        {
            if (t.params[i].kind == templates::ArgKind::Type)
            {
                tparam_idx[t.params[i].name] = i;
            }
            else if (t.params[i].kind == templates::ArgKind::Value)
            {
                vparam_idx[t.params[i].name] = i;
            }
        }
        std::size_t pi = 0;
        for (; pi < pclauses.size() && pi < values.size(); ++pi)
        {
            auto ptoks     = tree.tokens(pclauses[pi], 64);
            bool p_is_pack = std::ranges::any_of(
                ptoks,
                [&](auto tk)
                {
                    return tree.get(tk).token == Token::Ellipsis;
                }
            );
            auto sids = tree.collect(
                pclauses[pi],
                "simple-template-id",
                opt_.max_region_nodes
            );
            if (!sids.empty())
            {
                NodeId outer_sid = sids.front();
                for (auto c : sids)
                {
                    if (tree.get(c).span.range.length
                        > tree.get(outer_sid).span.range.length)
                    {
                        outer_sid = c;
                    }
                }
                NodeId qual{};
                for (auto c : tree.collect(
                         pclauses[pi],
                         "named-type-core",
                         opt_.max_region_nodes
                     ))
                {
                    if (tree.get(c).span.range.begin
                            <= tree.get(outer_sid).span.range.begin
                        && tree.get(c).span.range.end()
                               >= tree.get(outer_sid).span.range.end())
                    {
                        qual = tree.direct(c, "nested-name-specifier");
                        break;
                    }
                }
                SymbolId pat_sym{};
                try
                {
                    pat_sym =
                        type_template_symbol(tree, outer_sid, t.scope, qual);
                }
                catch (...)
                {}
                auto sub_list =
                    tree.direct(outer_sid, "template-argument-list");
                auto sub_items      = sub_list
                                          ? argument_items(
                                                tree,
                                                sub_list,
                                                "template-argument-list",
                                                "template-argument"
                                            )
                                          : std::vector<std::pair<NodeId, bool>>{};
                auto try_match_spec = [&](TypeId cand_t) -> bool
                {
                    auto sp_it = record_specialization_info_.find(
                        types_.unqualify(cand_t)
                    );
                    if (sp_it == record_specialization_info_.end())
                    {
                        return false;
                    }
                    std::size_t alias_arg_offset = 0;
                    if (pat_sym && sp_it->second.primary != pat_sym)
                    {
                        // Unwrap alias templates (e.g. `std::vector<T>` ->
                        // `luna::vector<T, ...>`, `index_sequence<Is...>` ->
                        // `integer_sequence<size_t, Is...>`)
                        SymbolId s = pat_sym;
                        for (int hop = 0; hop < 8 && s != sp_it->second.primary
                                          && ast_alias_templates_.contains(s);
                             ++hop)
                        {
                            auto& at = ast_alias_templates_.at(s);
                            Tree atree(*graph_, at.file, opt_.max_region_nodes);
                            auto asids = atree.collect(
                                at.rhs_node,
                                "simple-template-id",
                                opt_.max_region_nodes
                            );
                            if (asids.empty())
                            {
                                break;
                            }
                            NodeId aout = asids.front();
                            for (auto c : asids)
                            {
                                if (atree.get(c).span.range.length
                                    > atree.get(aout).span.range.length)
                                {
                                    aout = c;
                                }
                            }
                            if (!at.params.empty())
                            {
                                auto alist = atree.direct(
                                    aout,
                                    "template-argument-list"
                                );
                                auto aitems =
                                    alist ? argument_items(
                                                atree,
                                                alist,
                                                "template-argument-list",
                                                "template-argument"
                                            )
                                          : std::vector<
                                                std::pair<NodeId, bool>>{};
                                for (std::size_t ai = 0; ai < aitems.size();
                                     ++ai)
                                {
                                    auto ats =
                                        atree.tokens(aitems[ai].first, 8);
                                    if (ats.size() == 1
                                        && atree.get(ats[0]).token
                                               == Token::Identifier
                                        && atree.identifier(ats[0])
                                               == at.params[0].name)
                                    {
                                        alias_arg_offset += ai;
                                        break;
                                    }
                                }
                            }
                            NodeId aqual{};
                            for (auto c : atree.collect(
                                     at.rhs_node,
                                     "named-type-core",
                                     opt_.max_region_nodes
                                 ))
                            {
                                if (atree.get(c).span.range.begin
                                        <= atree.get(aout).span.range.begin
                                    && atree.get(c).span.range.end()
                                           >= atree.get(aout).span.range.end())
                                {
                                    aqual = atree.direct(
                                        c,
                                        "nested-name-specifier"
                                    );
                                    break;
                                }
                            }
                            try
                            {
                                s = type_template_symbol(
                                    atree,
                                    aout,
                                    at.scope,
                                    aqual
                                );
                            }
                            catch (...)
                            {
                                break;
                            }
                        }
                        if (s != sp_it->second.primary)
                        {
                            return false;
                        }
                    }
                    // Verify already-bound slots (e.g. explicit `I=0` in
                    // `tuple_leaf<I, T>`) match this specialization!
                    auto arg_matches = [](templates::Argument const& a,
                                          templates::Argument const& b)
                    {
                        if (a.kind != b.kind)
                        {
                            return false;
                        }
                        if (a.kind == templates::ArgKind::Value)
                        {
                            return a.value.bits == b.value.bits
                                   && a.value.negative() == b.value.negative();
                        }
                        return a == b;
                    };
                    for (std::size_t si = 0; si < sub_items.size(); ++si)
                    {
                        if (sub_items[si].second)
                        {
                            break;
                        }
                        if (alias_arg_offset + si >= sp_it->second.args.size())
                        {
                            return false;
                        }
                        auto ats = tree.tokens(sub_items[si].first, 8);
                        if (ats.size() == 1
                            && tree.get(ats[0]).token == Token::Identifier)
                        {
                            auto aname = tree.identifier(ats[0]);
                            if (auto it = tparam_idx.find(aname);
                                it != tparam_idx.end() && slots[it->second]
                                && !arg_matches(
                                    *slots[it->second],
                                    sp_it->second.args[alias_arg_offset + si]
                                ))
                            {
                                return false;
                            }
                            if (auto vit = vparam_idx.find(aname);
                                vit != vparam_idx.end() && slots[vit->second]
                                && !arg_matches(
                                    *slots[vit->second],
                                    sp_it->second.args[alias_arg_offset + si]
                                ))
                            {
                                return false;
                            }
                        }
                    }
                    for (std::size_t si = 0; si < sub_items.size(); ++si)
                    {
                        if (sub_items[si].second)
                        {
                            if (has_pack && pack_args.empty()
                                && alias_arg_offset + si
                                       <= sp_it->second.args.size())
                            {
                                pack_args.assign(
                                    sp_it->second.args.begin()
                                        + alias_arg_offset + si,
                                    sp_it->second.args.end()
                                );
                            }
                            break;
                        }
                        if (alias_arg_offset + si >= sp_it->second.args.size())
                        {
                            break;
                        }
                        auto ats = tree.tokens(sub_items[si].first, 8);
                        if (ats.size() == 1
                            && tree.get(ats[0]).token == Token::Identifier)
                        {
                            auto aname = tree.identifier(ats[0]);
                            if (auto it = tparam_idx.find(aname);
                                it != tparam_idx.end() && !slots[it->second]
                                && sp_it->second.args[alias_arg_offset + si]
                                           .kind
                                       == templates::ArgKind::Type)
                            {
                                slots[it->second] =
                                    sp_it->second.args[alias_arg_offset + si];
                            }
                            else if (
                                auto vit = vparam_idx.find(aname);
                                vit != vparam_idx.end() && !slots[vit->second]
                                && sp_it->second.args[alias_arg_offset + si]
                                           .kind
                                       == templates::ArgKind::Value
                            )
                            {
                                slots[vit->second] =
                                    sp_it->second.args[alias_arg_offset + si];
                            }
                        }
                    }
                    return true;
                };
                auto arg_rec =
                    types_.unqualify(types_.remove_reference(values[pi].type));
                bool matched = try_match_spec(arg_rec);
                if (!matched && types_.record(arg_rec))
                {
                    walk_bases(
                        arg_rec,
                        [&](TypeId bt, std::span<std::uint32_t const>)
                        {
                            if (!matched)
                            {
                                matched = try_match_spec(bt);
                            }
                        },
                        true
                    );
                }
                if (matched)
                {
                    continue;
                }
                if (!p_is_pack)
                {
                    continue;
                }
            }
            if (p_is_pack)
            {
                if (has_pack && pack_args.empty())
                {
                    bool pack_rref = false, pack_const = false;
                    for (auto tk : ptoks)
                    {
                        if (tree.get(tk).token == Token::KwConst)
                        {
                            pack_const = true;
                        }
                        else if (tree.spelling(tk) == "&&")
                        {
                            pack_rref = true;
                        }
                    }
                    for (std::size_t k = pi; k < values.size(); ++k)
                    {
                        TypeId vt = types_.remove_reference(values[k].type);
                        if (pack_rref && !pack_const
                            && values[k].category == Category::LValue)
                        {
                            vt = types_.ref(vt, true);
                        }
                        else
                        {
                            vt = types_.unqualify(vt);
                        }
                        pack_args.push_back(templates::Argument::type_arg(vt));
                    }
                }
                break;
            }
            bool        is_rref = false, is_lref = false, is_ptr = false,
                        is_const = false;
            std::string tname;
            for (auto tk : ptoks)
            {
                auto tok = tree.get(tk).token;
                auto sp  = tree.spelling(tk);
                if (tok == Token::KwConst)
                {
                    is_const = true;
                }
                else if (sp == "&&")
                {
                    is_rref = true;
                }
                else if (sp == "&")
                {
                    is_lref = true;
                }
                else if (sp == "*")
                {
                    is_ptr = true;
                }
                else if (
                    tok == Token::Identifier && tname.empty()
                    && tparam_idx.contains(tree.identifier(tk))
                )
                {
                    tname = tree.identifier(tk);
                }
            }
            if (tname.empty())
            {
                auto psp      = tree.direct(pclauses[pi], "decl-specifier-seq");
                bool has_auto = false;
                if (psp)
                {
                    for (auto tk : tree.tokens(psp, 16))
                    {
                        if (tree.get(tk).token == Token::KwAuto)
                        {
                            has_auto = true;
                            break;
                        }
                    }
                }
                if (has_auto)
                {
                    std::string cand = "$ab" + std::to_string(pi);
                    if (tparam_idx.contains(cand))
                    {
                        tname = cand;
                    }
                    else
                    {
                        for (auto& [tn, ti] : tparam_idx)
                        {
                            if (tn.starts_with("$ab") && !slots[ti])
                            {
                                tname = tn;
                                break;
                            }
                        }
                    }
                }
            }
            if (!tname.empty())
            {
                std::size_t si = tparam_idx.at(tname);
                if (si >= slots.size())
                    fail(Error::NoCandidate, "unexpanded template parameter pack");
                if (slots[si] && si >= supplied && !is_ptr && !is_lref && !is_rref)
                {
                    // Repeated by-value parameters independently deduce T.
                    // A supplied template argument instead permits conversion.
                    auto spec = tree.direct(pclauses[pi], "decl-specifier-seq");
                    if (spec && tree.spelling(spec) == tname
                        && slots[si]->type != types_.unqualify(decay(types_, values[pi].type)))
                        fail(Error::NoCandidate, "conflicting deductions for a template parameter");
                }
                if (!slots[si])
                {
                    TypeId at = values[pi].type;
                    if (is_ptr)
                    {
                        auto dt = decay(types_, at);
                        if (types_.get(dt).kind != TypeKind::Pointer)
                        {
                            fail(
                                Error::NoCandidate,
                                "pointer deduction mismatch"
                            );
                        }
                        at = types_.unqualify(types_.get(dt).element);
                    }
                    else if (is_rref && !is_const)
                    {
                        at = types_.remove_reference(at);
                        if (values[pi].category == Category::LValue)
                        {
                            at = types_.ref(at, true);
                        }
                        else
                        {
                            at = types_.unqualify(at);
                        }
                    }
                    else if (is_lref)
                    {
                        at = types_.remove_reference(at);
                        if (is_const)
                        {
                            at = types_.remove_cv(at, CV::Const);
                        }
                    }
                    else
                    {
                        at = types_.unqualify(decay(types_, at));
                    }
                    slots[si] = templates::Argument::type_arg(at);
                }
            }
        }
        std::vector<templates::Argument> args;
        {
            auto dscope = scopes_.create(t.file, t.scope);
            scopes_.set_allow_late_decl(dscope, true);

            struct CloseDScope
            {
                Scopes& s;
                ScopeId id;

                ~CloseDScope()
                {
                    s.close(id);
                }
            } close_dscope{scopes_, dscope};

            BoundTypes bound(*this);
            for (std::size_t i = 0; i < fixed; ++i)
            {
                if (!slots[i])
                {
                    if (!t.params[i].default_syntax)
                    {
                        fail(
                            Error::NoCandidate,
                            "undeduced AST function template parameter"
                        );
                    }
                    slots[i] = (t.params[i].kind == templates::ArgKind::Type)
                                   ? templates::Argument::type_arg(type_id(
                                         tree,
                                         t.params[i].default_syntax,
                                         dscope
                                     ))
                                   : value_argument(
                                         tree,
                                         t.params[i].default_syntax,
                                         dscope
                                     );
                }
                args.push_back(*slots[i]);
                auto& a = args.back();
                if (t.params[i].kind == templates::ArgKind::Value
                    && a.kind == templates::ArgKind::Value
                    && t.params[i].type_spec)
                {
                    try
                    {
                        auto ps =
                            specifiers(tree, t.params[i].type_spec, dscope);
                        if (!ps.automatic && ps.type)
                        {
                            if (auto fmt = types_.integral(ps.type))
                            {
                                a = templates::Argument::value_arg(
                                    types_.unqualify(ps.type),
                                    a.value.cast(fmt->format)
                                );
                            }
                        }
                    }
                    catch (...)
                    {}
                }
                if (a.kind == templates::ArgKind::Type)
                {
                    bound.add(scopes_.declare(
                        dscope,
                        {t.params[i].name,
                         NameKind::Type,
                         a.type,
                         t.params[i].syntax,
                         t.file,
                         0}
                    ));
                }
                else if (a.kind == templates::ArgKind::Value)
                {
                    bound.add(scopes_.declare(
                        dscope,
                        {t.params[i].name,
                         NameKind::Variable,
                         types_.qualify(a.type, CV::Const),
                         t.params[i].syntax,
                         t.file,
                         0,
                         {},
                         false,
                         a.value}
                    ));
                }
            }
        }
        if (has_pack)
        {
            args.insert(args.end(), pack_args.begin(), pack_args.end());
        }
        return args;
    }

    std::optional<std::size_t> Session::instantiate_member_template(
        TypeId                               owner,
        SymbolId                             primary,
        std::span<Expr const>                values,
        std::span<templates::Argument const> explicit_args
    )
    {
        Depth d(*this);
        auto  ait = ast_function_templates_.find(primary);
        if (ait == ast_function_templates_.end())
        {
            return std::nullopt;
        }
        auto&                            t         = ait->second;
        auto                             uowner    = types_.unqualify(owner);
        auto                             owner_ent = types_.get(uowner).entity;
        std::vector<templates::Argument> args;
        try
        {
            args = deduce_ast_template_args(t, values, explicit_args);
        }
        catch (Failure const&)
        {
            return std::nullopt;
        }
        auto key = std::tuple{owner_ent, primary, args};
        if (auto it = ast_member_instances_.find(key);
            it != ast_member_instances_.end())
        {
            if (it->second < record_methods_[owner_ent].size())
            {
                return it->second;
            }
            ast_member_instances_.erase(it);
        }

        Tree        tree(*graph_, t.file, opt_.max_region_nodes);
        bool        has_pack = !t.params.empty() && t.params.back().pack;
        std::size_t fixed    = t.params.size() - std::size_t(has_pack);

        auto entity = graph_->create(ast::NodeKind::FunctionDefinition);
        raw_publish(
            entity,
            st::Field(st::Facet::SyntaxClosed),
            st::Value::boolean(true)
        );
        raw_publish(entity, InstanceOrigin, st::Value::node(t.syntax));
        AnnotationContext ctx{entity, tree.get(t.origin).span};
        ctx.nodes.emplace(t.syntax, entity);
        for (auto& p : t.params)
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

        auto inner = scopes_.create(t.file, t.scope);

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
        bind_enclosing_packs(t.scope, pack_bindings);
        TypeTemplateBindings     ttb(*this);
        VariableTemplateBindings vtb(*this);
        ConceptBindings          cb(*this);
        for (std::size_t i = 0; i < fixed; ++i)
        {
            bind_ast_template_arg(
                inner,
                t.params[i],
                args[i],
                t.file,
                bound,
                ttb,
                vtb,
                cb
            );
        }
        if (has_pack)
        {
            auto& p    = t.params.back();
            auto  dep  = p.kind == templates::ArgKind::Type
                             ? types_.nominal(TypeKind::Dependent, p.syntax)
                             : types_.builtin(Builtin::ULongLong);
            auto  psym = scopes_.declare(
                inner,
                {p.name,
                 p.kind == templates::ArgKind::Type ? NameKind::Type
                                                    : NameKind::Variable,
                 dep,
                 annotation_node(p.syntax),
                 t.file,
                 0}
            );
            pack_bindings.add(
                psym,
                std::span<templates::Argument const>(args).subspan(fixed)
            );
        }
        auto check_tc = [&](NodeId tc, templates::Argument const& a) -> bool
        {
            if (!tc)
            {
                return true;
            }
            auto cn = tree.direct(tc, "concept-name");
            if (!cn)
            {
                return true;
            }
            auto   ctok  = tree.simple_identifier(cn);
            auto   cname = tree.identifier(ctok);
            Lookup cr;
            if (auto q = tree.direct(tc, "nested-name-specifier"))
            {
                std::vector<std::string> qs;
                bool                     abs = false;
                for (auto tk : tree.tokens(q, 64))
                {
                    if (tree.get(tk).token == Token::ScopeResolution
                        && qs.empty())
                    {
                        abs = true;
                    }
                    else if (tree.get(tk).token == Token::Identifier)
                    {
                        qs.push_back(tree.identifier(tk));
                    }
                }
                qs.push_back(cname);
                cr = qualified_lookup(
                    t.scope,
                    qs,
                    tree.get(ctok).span.range.begin,
                    abs
                );
            }
            else
            {
                cr = lookup(t.scope, cname, tree.get(ctok).span.range.begin);
            }
            if (cr.status != Status::Valid || cr.symbols.size() != 1
                || !concepts_.contains(cr.symbols.front()))
            {
                return true;
            }
            std::vector<templates::Argument> cargs;
            cargs.push_back(a);
            if (tree.direct(tc, "template-argument-list"))
            {
                for (auto& ea : explicit_template_arguments(tree, tc, inner))
                {
                    cargs.push_back(ea);
                }
            }
            return evaluate_concept(cr.symbols.front(), std::move(cargs));
        };
        for (std::size_t i = 0; i < fixed; ++i)
        {
            if (t.params[i].type_constraint
                && !check_tc(t.params[i].type_constraint, args[i]))
            {
                return std::nullopt;
            }
        }
        if (t.head_constraint
            && !satisfies_constraint(tree, t.head_constraint, inner))
        {
            return std::nullopt;
        }
        if (t.tail_constraint
            && !satisfies_constraint(tree, t.tail_constraint, inner))
        {
            return std::nullopt;
        }

        auto&       mvec = record_methods_[owner_ent];
        std::size_t idx  = mvec.size();
        register_method(
            tree,
            t.syntax,
            uowner,
            inner,
            Access::Public,
            NodeId{}
        );
        if (record_methods_[owner_ent].size() <= idx)
        {
            return std::nullopt;
        }
        record_methods_[owner_ent][idx].from_template = true;
        ast_member_instances_.emplace(key, idx);
        try
        {
            compile_method(
                tree,
                record_methods_[owner_ent][idx],
                uowner,
                inner
            );
        }
        catch (...)
        {
            std::erase_if(
                ast_member_instances_,
                [&](auto const& kv)
                {
                    return std::get<0>(kv.first) == owner_ent
                           && kv.second >= idx;
                }
            );
            if (record_methods_[owner_ent].size() > idx)
            {
                record_methods_[owner_ent].resize(idx);
            }
            throw;
        }
        return idx;
    }

    SymbolId Session::instantiate_function(
        SymbolId                         primary,
        std::span<Expr const>            values,
        std::vector<templates::Argument> explicit_args
    )
    {
        Depth d(*this);
        if (auto ait = ast_function_templates_.find(primary);
            ait != ast_function_templates_.end())
        {
            auto&          t = ait->second;
            Tree           tree(*graph_, t.file, opt_.max_region_nodes);
            DiagFrameGuard diag_frame(
                *this,
                to_diag_span(tree, t.syntax),
                "in instantiation of function template '"
                    + scopes_.get(primary).name + "'"
            );
            bool        has_pack = !t.params.empty() && t.params.back().pack;
            std::size_t fixed    = t.params.size() - std::size_t(has_pack);
            auto   args = deduce_ast_template_args(t, values, explicit_args);
            NodeId dn   = tree.direct(t.syntax, "declarator");
            if (!dn)
            {
                if (auto il = tree.direct(t.syntax, "init-declarator-list"))
                {
                    auto items = tree.collect(il, "init-declarator", 2);
                    if (!items.empty())
                    {
                        dn = tree.direct(items[0], "declarator");
                    }
                }
            }
            auto key = std::pair{primary, args};
            if (auto it = ast_function_instances_.find(key);
                it != ast_function_instances_.end())
            {
                return it->second;
            }

            auto entity = graph_->create(ast::NodeKind::FunctionDefinition);
            raw_publish(
                entity,
                st::Field(st::Facet::SyntaxClosed),
                st::Value::boolean(true)
            );
            raw_publish(entity, InstanceOrigin, st::Value::node(t.syntax));
            AnnotationContext ctx{entity, tree.get(t.origin).span};
            ctx.nodes.emplace(t.syntax, entity);
            for (auto& p : t.params)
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

            auto inner = scopes_.create(t.file, t.scope);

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
            TypeTemplateBindings     ttb(*this);
            VariableTemplateBindings vtb(*this);
            ConceptBindings          cb(*this);

            struct PrettyGuard
            {
                Session&    s;
                std::string old;

                ~PrettyGuard()
                {
                    s.active_pretty_function_ = std::move(old);
                }
            } pretty_guard{*this, active_pretty_function_};

            for (std::size_t i = 0; i < fixed; ++i)
            {
                auto& p = t.params[i];
                auto& a = args[i];
                bind_ast_template_arg(inner, p, a, t.file, bound, ttb, vtb, cb);
                if (a.kind == templates::ArgKind::Value && p.type_spec)
                {
                    auto pts = tree.tokens(p.type_spec, 4);
                    if (!pts.empty() && tree.get(pts[0]).token == Token::KwAuto)
                    {
                        if (auto nit = nttp_subobject_names_.find(a.value.bits);
                            nit != nttp_subobject_names_.end())
                        {
                            active_pretty_function_ =
                                "consteval std::string_view "
                                + scopes_.get(primary).name + "() [" + p.name
                                + " = " + nit->second + "]";
                        }
                    }
                }
            }
            if (has_pack)
            {
                auto& p    = t.params.back();
                auto  dep  = p.kind == templates::ArgKind::Type
                                 ? types_.nominal(TypeKind::Dependent, p.syntax)
                                 : types_.builtin(Builtin::ULongLong);
                auto  psym = scopes_.declare(
                    inner,
                    {p.name,
                     p.kind == templates::ArgKind::Type ? NameKind::Type
                                                        : NameKind::Variable,
                     dep,
                     annotation_node(p.syntax),
                     t.file,
                     0}
                );
                pack_bindings.add(
                    psym,
                    std::span<templates::Argument const>(args).subspan(fixed)
                );
            }
            auto check_tc = [&](NodeId tc, templates::Argument const& a) -> bool
            {
                if (!tc)
                {
                    return true;
                }
                auto cn = tree.direct(tc, "concept-name");
                if (!cn)
                {
                    return true;
                }
                auto   ctok  = tree.simple_identifier(cn);
                auto   cname = tree.identifier(ctok);
                Lookup cr;
                if (auto q = tree.direct(tc, "nested-name-specifier"))
                {
                    std::vector<std::string> qs;
                    bool                     abs = false;
                    for (auto tk : tree.tokens(q, 64))
                    {
                        if (tree.get(tk).token == Token::ScopeResolution
                            && qs.empty())
                        {
                            abs = true;
                        }
                        else if (tree.get(tk).token == Token::Identifier)
                        {
                            qs.push_back(tree.identifier(tk));
                        }
                    }
                    qs.push_back(cname);
                    cr = qualified_lookup(
                        t.scope,
                        qs,
                        tree.get(ctok).span.range.begin,
                        abs
                    );
                }
                else
                {
                    cr =
                        lookup(t.scope, cname, tree.get(ctok).span.range.begin);
                }
                if (cr.status != Status::Valid || cr.symbols.size() != 1
                    || !concepts_.contains(cr.symbols.front()))
                {
                    return true;
                }
                std::vector<templates::Argument> cargs;
                cargs.push_back(a);
                if (tree.direct(tc, "template-argument-list"))
                {
                    for (auto& ea :
                         explicit_template_arguments(tree, tc, inner))
                    {
                        cargs.push_back(ea);
                    }
                }
                return evaluate_concept(cr.symbols.front(), std::move(cargs));
            };
            for (std::size_t i = 0; i < fixed; ++i)
            {
                if (t.params[i].type_constraint
                    && !check_tc(t.params[i].type_constraint, args[i]))
                {
                    fail(Error::NoCandidate, "unsatisfied AST type-constraint");
                }
            }
            if (t.head_constraint
                && !satisfies_constraint(tree, t.head_constraint, inner))
            {
                fail(
                    Error::NoCandidate,
                    "unsatisfied AST template-head constraint"
                );
            }
            if (t.tail_constraint
                && !satisfies_constraint(tree, t.tail_constraint, inner))
            {
                fail(Error::NoCandidate, "unsatisfied AST trailing constraint");
            }
            auto sp          = tree.direct(t.syntax, "decl-specifier-seq");
            auto spec        = specifiers(tree, sp, inner);
            auto attrs = attributes(tree, tree.direct(t.syntax, "attribute-specifier-seq"),
                                    AttrPosition::Function, inner);
            spec.prefer_constant |= attrs.comptime;
            spec.always_inline |= attrs.always_inline;
            bool auto_return = spec.automatic;
            if (spec.automatic)
            {
                spec.type = types_.qualify(
                    types_.nominal(TypeKind::Dependent, t.syntax),
                    spec.cv
                );
                spec.automatic = false;
            }
            auto decl = [&]
            {
                std::vector<TypeId> ab_types;
                for (std::size_t i = 0; i < fixed; ++i)
                {
                    if (t.params[i].name.starts_with("$ab")
                        && args[i].kind == templates::ArgKind::Type)
                    {
                        ab_types.push_back(args[i].type);
                    }
                }
                struct AbbrevGuard
                {
                    Session&            s;
                    std::vector<TypeId> old_t;
                    std::size_t         old_i;
                    ~AbbrevGuard()
                    {
                        s.active_abbreviated_types_ = std::move(old_t);
                        s.active_abbreviated_index_ = old_i;
                    }
                } ab_guard{
                    *this,
                    std::move(active_abbreviated_types_),
                    active_abbreviated_index_
                };
                active_abbreviated_types_ = std::move(ab_types);
                active_abbreviated_index_ = 0;
                return declarator(
                    tree,
                    dn,
                    spec.type,
                    inner,
                    auto_return,
                    false,
                    true
                );
            }();
            auto sym = function(
                tree,
                t.syntax,
                std::move(decl),
                spec,
                suppress_template_body_ ? NodeId{} : t.body,
                inner,
                {},
                primary
            );
            ast_function_instances_.emplace(std::move(key), sym);
            return sym;
        }
        auto& t         = function_templates_.at(primary);
        auto& signature = types_.get(t.pattern.type);
        bool  packed =
            !t.parameters.empty() && t.parameters.back().parameter.pack;
        auto fixed = t.parameters.size() - std::size_t(packed);
        bool fp =
            !t.pattern.parameters.empty() && t.pattern.parameters.back().pack;
        auto fixed_params = signature.parameters.size() - std::size_t(fp);
        if ((fp ? values.size() < fixed_params : values.size() != fixed_params)
            || (!packed && explicit_args.size() > fixed))
        {
            fail(Error::NoCandidate, "function template arity");
        }
        if (fp
            && (!packed
                || t.parameters.back().parameter.kind
                       != templates::ArgKind::Type))
        {
            fail(Error::Conflict, "invalid function parameter pack pattern");
        }
        std::vector<std::optional<templates::Argument>> slots(fixed);
        auto supplied = std::min(fixed, explicit_args.size());
        for (std::size_t i = 0; i < supplied; ++i)
        {
            slots[i] = explicit_args[i];
        }
        for (std::size_t i = 0; i < fixed_params; ++i)
        {
            deduce_function_parameter(
                t,
                signature.parameters[i],
                decay(types_, values[i].type),
                slots,
                supplied
            );
        }
        std::vector<templates::Argument> args;
        args.reserve(std::max(fixed, explicit_args.size()));
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            if (slots[i])
            {
                args.push_back(*slots[i]);
            }
            else if (t.parameters[i].parameter.default_value)
            {
                args.push_back(*t.parameters[i].parameter.default_value);
            }
            else
            {
                fail(
                    Error::NoCandidate,
                    "undeduced function template parameter"
                );
            }
        }
        if (packed)
        {
            args.insert(
                args.end(),
                explicit_args.begin() + supplied,
                explicit_args.end()
            );
        }
        if (fp)
        {
            auto pack_count   = args.size() - fixed,
                 actual_count = values.size() - fixed_params;
            if (pack_count > actual_count)
            {
                fail(
                    Error::NoCandidate,
                    "too few function arguments for explicit pack"
                );
            }
            for (std::size_t i = pack_count; i < actual_count; ++i)
            {
                args.push_back(
                    templates::Argument::type_arg(
                        decay(types_, values[fixed_params + i].type)
                    )
                );
            }
        }
        auto canonical = packed ? templates_.normalize_arguments(
                                      template_ids_.at(primary),
                                      1,
                                      args
                                  )
                                : std::vector<templates::Argument>{};
        // ADL augmentation already ran in Session::call for unqualified calls;
        // allow instantiating function templates with record/enum/function
        // arguments.
        auto instance = templates_.request(
            {template_ids_.at(primary),
             1,
             template_environments_.at(primary),
             std::move(args),
             templates::Context::Required}
        );
        if (auto it = function_instances_.find(instance);
            it != function_instances_.end())
        {
            return it->second;
        }
        templates::Snapshot snap = templates_.inspect(instance);
        for (std::size_t fuel = opt_.max_template_steps;
             snap.state != templates::State::Complete;)
        {
            if (snap.state >= templates::State::Sfinae)
            {
                fail(snap.error, "function signature substitution failed");
            }
            if (!fuel)
            {
                fail(Error::Budget, "function template step budget");
            }
            auto n = templates_.pump(std::min<std::size_t>(fuel, 1024), stop_);
            if (!n)
            {
                fail(Error::Missing, "function template awaits a fact");
            }
            fuel -= n;
            snap = templates_.inspect(instance);
        }
        auto count = t.parameters.size();
        if (snap.results.size() != count + fixed_params + 1)
        {
            fail(Error::Conflict, "function template result arity");
        }
        auto as_type = [&](std::size_t i)
        {
            auto a = snap.results.at(i);
            if (a.kind != templates::ArgKind::Type || !types_.owns(a.type))
            {
                fail(Error::Conflict, "function template result type");
            }
            return a.type;
        };
        auto                decl = t.pattern;
        std::vector<TypeId> params;
        if (fp)
        {
            decl.expanded_pack = decl.parameters.back();
            decl.parameters.pop_back();
        }
        for (std::size_t i = 0; i < decl.parameters.size(); ++i)
        {
            decl.parameters[i].type = as_type(count + 1 + i);
            params.push_back(decl.parameters[i].type);
        }
        if (fp)
        {
            for (auto a :
                 std::span<templates::Argument const>(canonical).subspan(fixed))
            {
                if (a.kind != templates::ArgKind::Type
                    || types_.is_void(a.type))
                {
                    fail(Error::Type, "invalid pack parameter type");
                }
                if (types_.reference(a.type))
                {
                    fail(Error::Unsupported, "reference pack parameter type");
                }
                params.push_back(a.type);
                decl.parameters.push_back(
                    {decl.expanded_pack->syntax, {}, a.type}
                );
            }
        }
        decl.type = types_.function(
            as_type(count),
            std::move(params),
            false,
            signature.noexcept_
        );
        // Check viability before materializing the body. Unsupported
        // candidate ranking and ADL are not silently treated as failure.
        auto& actual_signature = types_.get(decl.type);
        if (actual_signature.parameters.size() != values.size())
        {
            fail(Error::Type, "substituted function parameter arity");
        }
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            auto cr =
                convert(types_, values[i], actual_signature.parameters[i]);
            if (cr.status != Status::Valid)
            {
                if (cr.status == Status::Invalid)
                {
                    fail(
                        Error::NoCandidate,
                        ("template parameter conversion failed at argument "
                         + std::to_string(i))
                            .c_str()
                    );
                }
                require(cr.status, Error::NoCandidate);
            }
        }
        auto file = graph_->info(t.syntax).file;
        Tree tree(*graph_, file, opt_.max_region_nodes);
        auto entity = graph_->create(ast::NodeKind::FunctionDefinition);
        raw_publish(
            entity,
            st::Field(st::Facet::SyntaxClosed),
            st::Value::boolean(true)
        );
        raw_publish(entity, InstanceOrigin, st::Value::node(t.syntax));
        auto& serial = specialization_counts_[primary];
        if (serial >= 0x100000u)
        {
            fail(Error::Budget, "function specialization budget");
        }
        raw_publish(
            t.origin,
            TemplateSpecialization(serial++),
            st::Value::node(entity)
        );
        AnnotationContext context{entity, tree.get(t.origin).span};
        context.nodes.emplace(t.syntax, entity);
        for (auto& p : t.parameters)
        {
            context.parameter_names.insert(tree.identifier(p.token));
        }

        struct Restore
        {
            Session&           s;
            AnnotationContext* old;

            ~Restore()
            {
                s.annotation_ = old;
            }
        } restore{*this, annotation_};

        annotation_                    = &context;
        auto                     inner = scopes_.create(file, t.scope);
        BoundTypes               bound(*this);
        PackBindings             pack_bindings(*this);
        ConceptBindings          concept_bindings(*this);
        VariableTemplateBindings variable_bindings(*this);
        for (std::size_t i = 0; i < count; ++i)
        {
            auto& p    = t.parameters[i];
            auto  arg  = snap.results[i];
            auto  name = tree.identifier(p.token);
            auto  tok  = tree.get(p.token);
            if (p.parameter.pack)
            {
                auto values_ =
                    std::span<templates::Argument const>(canonical).subspan(i);
                if (arg.kind != templates::ArgKind::Value
                    || arg.value.bits != values_.size())
                {
                    fail(Error::Conflict, "FSM pack size mismatch");
                }
                auto type = p.parameter.kind == templates::ArgKind::Type
                                ? types_.nominal(TypeKind::Dependent, p.syntax)
                                : p.parameter.value_type;
                auto sym  = scopes_.declare(
                    inner,
                    {name,
                     p.parameter.kind == templates::ArgKind::Type
                         ? NameKind::Type
                         : NameKind::Variable,
                     type,
                     annotation_node(p.syntax),
                     file,
                     tok.span.range.end()}
                );
                pack_bindings.add(sym, values_);
                continue;
            }
            if (arg.kind == templates::ArgKind::Type)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Type,
                     arg.type,
                     annotation_node(p.syntax),
                     file,
                     tok.span.range.end()}
                ));
            }
            else if (arg.kind == templates::ArgKind::Meta)
            {
                bound.add(bind_reflection_nttp(
                    inner,
                    name,
                    annotation_node(p.syntax),
                    file,
                    tok.span.range.end(),
                    arg
                ));
            }
            else if (arg.kind == templates::ArgKind::Value)
            {
                bound.add(scopes_.declare(
                    inner,
                    {name,
                     NameKind::Variable,
                     arg.type,
                     annotation_node(p.syntax),
                     file,
                     tok.span.range.end(),
                     {},
                     false,
                     arg.value}
                ));
            }
            else if (p.concept_template)
            {
                auto local = scopes_.declare(
                    inner,
                    {name,
                     NameKind::Concept,
                     types_.builtin(Builtin::Bool),
                     annotation_node(p.syntax),
                     file,
                     tok.span.range.end()}
                );
                concept_bindings.add(local, arg);
                bound.add(local);
            }
            else if (p.variable_template)
            {
                auto local = scopes_.declare(
                    inner,
                    {name,
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, p.syntax),
                     annotation_node(p.syntax),
                     file,
                     tok.span.range.end()}
                );
                variable_bindings.add(local, arg);
                bound.add(local);
            }
            else
            {
                fail(Error::Unsupported, "template-template argument");
            }
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            if (auto concept_id = t.parameters[i].concept_constraint)
            {
                auto ok = evaluate_concept(concept_id, {snap.results[i]});
                publish(
                    t.parameters[i].syntax,
                    st::Field(st::Facet::Constraints),
                    st::Value::boolean(ok)
                );
                if (!ok)
                {
                    fail(
                        Error::NoCandidate,
                        "unsatisfied constrained type parameter"
                    );
                }
            }
        }
        if (t.head_constraint
            && !satisfies_constraint(tree, t.head_constraint, inner))
        {
            fail(Error::NoCandidate, "unsatisfied template-head constraint");
        }
        if (t.tail_constraint
            && !satisfies_constraint(tree, t.tail_constraint, inner))
        {
            fail(Error::NoCandidate, "unsatisfied trailing constraint");
        }
        auto sym = function(
            tree,
            t.syntax,
            std::move(decl),
            t.spec,
            suppress_template_body_ ? NodeId{} : t.body,
            inner,
            instance,
            primary
        );
        scopes_.close(inner);
        return sym;
    }

    std::vector<std::pair<NodeId, bool>> Session::argument_items(
        Tree&            tree,
        NodeId           list,
        std::string_view list_kind,
        std::string_view item_kind
    )
    {
        std::vector<std::pair<NodeId, bool>> items;
        std::size_t                          fuel = opt_.max_region_nodes;
        while (list)
        {
            if (!fuel-- || items.size() >= opt_.templates.arguments)
            {
                fail(Error::Budget, "argument list budget");
            }
            auto item = tree.direct(list, item_kind);
            if (!item)
            {
                fail(Error::Conflict, "argument list item missing");
            }
            bool expansion = false;
            for (auto c : tree.kids(list))
            {
                c = tree.unwrap_optional(c);
                if (c && tree.get(c).leaf()
                    && tree.get(c).token == Token::Ellipsis)
                {
                    expansion = true;
                }
            }
            items.emplace_back(item, expansion);
            list = tree.direct(list, list_kind);
        }
        std::ranges::reverse(items);
        return items;
    }

    Session::MethodSet Session::method_set(TypeId object, std::string_view name)
    {
        Depth guard(*this);
        auto  type = types_.unqualify(object);
        (void)ensure_complete_record(type);
        auto* record = types_.record(type);
        if (!record)
        {
            return {};
        }
        MethodSet result{type};
        if (auto it = record_methods_.find(types_.get(type).entity);
            it != record_methods_.end())
        {
            for (auto& m : it->second)
            {
                if (m.name == name)
                {
                    result.methods.push_back(&m);
                }
            }
        }
        if (!result.methods.empty() || name == "operator=")
        {
            return result;
        }
        if (!record->virtual_bases.empty())
        {
            auto found = virtual_member_lookup(type, name);
            if (found.member)
            {
                return {.data = true};
            }
            if (!found.method)
            {
                return result;
            }
            SubobjectPath path(found.path.begin(), found.path.end());
            auto          owner = base_at(type, path);
            MethodSet     out{owner};
            out.accessible = found.accessible;
            for (auto& m : record_methods_.at(types_.get(owner).entity))
            {
                if (m.name == name)
                {
                    out.methods.push_back(&m);
                }
            }
            return out;
        }
        if (std::ranges::any_of(
                record->members,
                [&](auto& m)
                {
                    return m.name == name;
                }
            ))
        {
            return {.data = true};
        }
        for (auto& base : record->bases)
        {
            auto found = method_set(base.type, name);
            if (found.methods.empty() && !found.data)
            {
                continue;
            }
            if (!result.methods.empty() || result.data)
            {
                fail(Error::Ambiguous, "ambiguous inherited member name");
            }
            found.accessible =
                found.accessible && base.access == Access::Public;
            result = std::move(found);
        }
        return result;
    }

    Session::EvalExpr Session::method_receiver(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto k = tree.kids(n);
        if (k.size() != 3)
        {
            fail(Error::Unsupported, "unsupported member call syntax");
        }
        auto obj = expression(tree, k[0], scope, b);
        auto op  = tree.single_spelling(k[1]);
        if (op == "->")
        {
            (void)ensure_complete_record(obj.expr.type);
            for (int hop = 0; hop < 8 && types_.record(obj.expr.type)
                              && has_method(obj.expr.type, "operator->");
                 ++hop)
            {
                obj = invoke_method(
                    b,
                    obj,
                    method_set(obj.expr.type, "operator->"),
                    {}
                );
                (void)ensure_complete_record(obj.expr.type);
            }
            auto& ptr = types_.get(obj.expr.type);
            if (ptr.kind == TypeKind::Pointer)
            {
                (void)ensure_complete_record(ptr.element);
            }
            if (ptr.kind != TypeKind::Pointer || !types_.record(ptr.element))
            {
                fail(Error::Type, "member call requires record pointer");
            }
            return object_expr(
                b,
                project_object(b, ptr.element, value_reg(b, obj)),
                ptr.element
            );
        }
        (void)ensure_complete_record(obj.expr.type);
        if (op != "." || !types_.record(obj.expr.type))
        {
            fail(Error::Type, "member call requires record object");
        }
        if (obj.object == vm::invalid && obj.address != vm::invalid)
        {
            obj = object_expr(
                b,
                project_object(b, obj.expr.type, obj.address),
                obj.expr.type,
                obj.expr.category
            );
        }
        return obj;
    }

    Session::EvalExpr Session::invoke_method(
        Builder&                       b,
        EvalExpr const&                raw_receiver,
        MethodSet const&               set,
        std::span<EvalExpr const>      values,
        std::span<std::uint32_t const> ends,
        std::span<std::size_t const>   temporary_ends
    )
    {
        EvalExpr receiver = raw_receiver;
        if (receiver.object == vm::invalid && receiver.address != vm::invalid)
        {
            (void)ensure_complete_record(receiver.expr.type);
            if (types_.record(receiver.expr.type))
            {
                receiver = object_expr(
                    b,
                    project_object(b, receiver.expr.type, receiver.address),
                    receiver.expr.type,
                    receiver.expr.category
                );
            }
        }
        if (receiver.address == vm::invalid || receiver.object == vm::invalid)
        {
            fail(Error::Unsupported, "member call needs addressable object");
        }
        if (set.methods.empty())
        {
            fail(Error::NoCandidate, "unknown member function");
        }
        std::vector<Expr> args{receiver.expr};
        for (auto& v : values)
        {
            args.push_back(v.expr);
        }
        std::vector<Candidate> candidates;
        for (std::size_t i = 0; i < set.methods.size(); ++i)
        {
            auto& m = *set.methods[i];
            if (m.ref == '&' && receiver.expr.category != Category::LValue
                && !contains(m.cv, CV::Const))
            {
                continue;
            }
            if (m.ref == 'r' && receiver.expr.category == Category::LValue)
            {
                continue;
            }
            auto params = types_.get(m.declaration.type).parameters;
            params.insert(
                params.begin(),
                method_object_parameter(m, set.owner, receiver.expr.category)
            );
            std::size_t dcnt = 0;
            if (auto dit = method_default_exprs_.find(m.function);
                dit != method_default_exprs_.end())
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
                 .parameters  = std::move(params),
                 .constraints = Status::Valid,
                 .variadic    = false,
                 .defaults    = dcnt}
            );
        }
        auto selected = overload_with(
            types_,
            candidates,
            args,
            [&](Expr e, TypeId to)
            {
                return conversion_sequence(e, to);
            }
        );
        if (selected.status != Status::Valid)
        {
            if (selected.status == Status::Invalid
                && (selected.error == Error::NoCandidate
                    || selected.error == Error::Ambiguous))
            {
                fail(
                    selected.error,
                    (std::string(
                         selected.error == Error::Ambiguous ? "ambiguous"
                                                            : "no viable"
                     )
                     + " overload for member function '"
                     + set.methods.front()->name + "'")
                        .c_str()
                );
            }
            require(selected.status, selected.error);
        }
        auto& m = *set.methods.at(selected.candidate - 1);
        if (m.deleted)
        {
            fail(Error::Deleted, "use of deleted member function");
        }
        if (!set.accessible
            || (m.access != Access::Public
                && !member_access_context(
                    b,
                    set.owner,
                    m.access,
                    false,
                    receiver.expr.type
                )))
        {
            fail(Error::Conversion, "inaccessible member function");
        }
        if (auto nmm = native_meta_methods_.find(m.function);
            nmm != native_meta_methods_.end())
        {
            return eval_native_meta_method(b, receiver, nmm->second, values);
        }
        auto&                 sig = types_.get(m.declaration.type);
        std::vector<EvalExpr> all_values(values.begin(), values.end());
        if (all_values.size() < sig.parameters.size())
        {
            auto dit = method_default_exprs_.find(m.function);
            if (dit == method_default_exprs_.end())
            {
                fail(Error::Type, "missing member default argument");
            }
            while (all_values.size() < sig.parameters.size())
            {
                auto idx             = all_values.size();
                auto [dnode, dscope] = dit->second.at(idx);
                if (!dnode)
                {
                    fail(Error::Type, "missing member default argument");
                }
                SuppressPublish sp_guard(*this);
                Tree            dtree(
                    *graph_,
                    graph_->info(dnode).file,
                    opt_.max_region_nodes
                );
                all_values.push_back(expression(dtree, dnode, dscope, b));
            }
        }
        std::vector<std::uint32_t> regs{receiver.address};
        std::vector<std::uint32_t> copies;
        std::uint32_t              shift      = 0;
        std::size_t                temp_shift = 0;
        for (std::size_t i = 0; i < all_values.size(); ++i)
        {
            auto          begin      = b.pc();
            auto          temp_begin = b.temporaries.size();
            auto          param      = sig.parameters[i];
            std::uint32_t r;
            if (types_.get(param).kind == TypeKind::Record)
            {
                auto c = conversion_sequence(all_values[i].expr, param);
                require(c.status, Error::Conversion);
                auto rid =
                    c.rank == ConversionRank::UserDefined
                        ? materialize_converting_record(b, all_values[i], param)
                        : record_source(b, all_values[i], param);
                if (rid == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "by-value record method argument requires addressable "
                        "source"
                    );
                }
                if (i + 1 < all_values.size())
                {
                    auto copy = temporary_object(b, param);
                    copy_initialize_aggregate(b, copy, rid);
                    copies.push_back(copy);
                    rid = copy;
                }
                r = b.objects.at(rid).address;
            }
            else
            {
                r = converted(b, all_values[i], param);
            }
            auto saved = b.reg();
            b.move(saved, r);
            regs.push_back(saved);
            if (i < ends.size())
            {
                auto count = b.pc() - begin;
                b.relocate_tail(begin, ends[i] + shift);
                shift += count;
                auto at = temporary_ends[i] + temp_shift;
                if (at > temp_begin)
                {
                    fail(
                        Error::Conflict,
                        "invalid member argument temporary ordering"
                    );
                }
                std::rotate(
                    b.temporaries.begin() + at,
                    b.temporaries.begin() + temp_begin,
                    b.temporaries.end()
                );
                temp_shift += b.temporaries.size() - temp_begin;
            }
        }
        if (types_.unqualify(receiver.expr.type) != set.owner)
        {
            regs[0] = adjust_base(
                b,
                receiver.address,
                receiver.expr.type,
                types_.qualify(set.owner, types_.get(receiver.expr.type).cv),
                false
            );
        }
        if (!types_.reference(sig.element))
        {
            (void)ensure_complete_record(sig.element);
        }
        bool returns_record =
            !types_.reference(sig.element)
            && types_.get(sig.element).kind == TypeKind::Record;
        std::uint32_t sret_obj = vm::invalid;
        if (returns_record)
        {
            sret_obj = temporary_object(b, sig.element);
            regs.push_back(b.objects.at(sret_obj).address);
        }
        if (set.qualified && m.pure)
        {
            fail(
                Error::Unsupported,
                "qualified pure virtual call requires a definition"
            );
        }
        b.may_throw |= !sig.noexcept_;
        auto dst = hidden_call(
            b,
            set.qualified || m.dispatch == vm::invalid ? m.function
                                                       : m.dispatch,
            regs
        );
        for (auto it = copies.rbegin(); it != copies.rend(); ++it)
        {
            destroy_projection(b, *it);
        }
        auto result = types_.remove_reference(sig.element);
        auto category =
            types_.reference(sig.element)
                ? types_.get(sig.element).kind == TypeKind::LReference
                      ? Category::LValue
                      : Category::XValue
                : Category::PRValue;
        if (returns_record)
        {
            arm_destructor(b, sret_obj);
            b.temporaries.push_back(sret_obj);
            auto res = object_expr(b, sret_obj, sig.element, Category::PRValue);
            res.temporary_root = sret_obj;
            return res;
        }
        if (types_.reference(sig.element))
        {
            if (types_.record(result))
            {
                return object_expr(
                    b,
                    project_object(b, result, dst),
                    result,
                    category
                );
            }
            return {{result, category}, vm::invalid, {}, dst};
        }
        return {{result, category}, dst};
    }

    Session::MethodSet Session::qualified_method_set(
        Tree&   tree,
        NodeId  name,
        ScopeId scope,
        TypeId  receiver
    )
    {
        auto tokens = tree.tokens(name, 4);
        if (tokens.size() == 1)
        {
            return method_set(receiver, tree.identifier(tokens.front()));
        }
        if (tokens.size() != 3 || tree.get(tokens[0]).token != Token::Identifier
            || tree.get(tokens[1]).token != Token::ScopeResolution
            || tree.get(tokens[2]).token != Token::Identifier)
        {
            fail(Error::Unsupported, "complex qualified member name");
        }
        auto  id   = single_name(tree, tokens[0], scope);
        auto& decl = scopes_.get(id);
        if (decl.kind != NameKind::Type || !types_.record(decl.type))
        {
            fail(Error::Type, "qualified member requires class name");
        }
        auto path = base_path(types_, receiver, decl.type);
        require(path.status, Error::Conversion);
        if (!path.accessible)
        {
            fail(Error::Conversion, "inaccessible qualified base");
        }
        auto result      = method_set(decl.type, tree.identifier(tokens[2]));
        result.qualified = true;
        return result;
    }

    Session::EvalExpr Session::method_call_args(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        Builder&         b,
        EvalExpr         receiver,
        MethodSet const& set
    )
    {
        std::vector<EvalExpr>      values;
        std::vector<std::uint32_t> ends;
        std::vector<std::size_t>   temp_ends;
        if (auto list = tree.direct(n, "expression-list"))
        {
            auto args = tree.direct(list, "initializer-list");
            for (auto [a, expand] : argument_items(
                     tree,
                     args,
                     "initializer-list",
                     "initializer-clause"
                 ))
            {
                if (expand)
                {
                    for (auto& ev : expand_pack_argument(tree, a, scope, b))
                    {
                        values.push_back(std::move(ev));
                        ends.push_back(b.pc());
                        temp_ends.push_back(b.temporaries.size());
                    }
                    continue;
                }
                values.push_back(expression(tree, a, scope, b));
                ends.push_back(b.pc());
                temp_ends.push_back(b.temporaries.size());
            }
        }
        return invoke_method(b, receiver, set, values, ends, temp_ends);
    }

    bool Session::try_nonmember_binary(
        Builder&         b,
        ScopeId          scope,
        ByteOffset       point,
        std::string_view spelling,
        EvalExpr const&  lhs,
        EvalExpr const&  rhs,
        EvalExpr&        out,
        bool             allow_ne_fallback
    )
    {
        last_binary_op_failure_.clear();
        auto try_op = [&](std::string_view op_name, bool invert) -> bool
        {
            std::string           name_str(op_name);
            std::vector<SymbolId> fsyms, tsums;
            std::set<SymbolId>    seen;
            auto                  consider = [&](SymbolId fs)
            {
                if (auto it = instance_primaries_.find(fs);
                    it != instance_primaries_.end())
                {
                    fs = it->second;
                }
                if (!seen.insert(fs).second)
                {
                    return;
                }
                if (ast_function_templates_.contains(fs)
                    || function_templates_.contains(fs))
                {
                    tsums.push_back(fs);
                    return;
                }
                auto& fd = scopes_.get(fs);
                if (fd.kind == NameKind::Function
                    && types_.get(fd.type).kind == TypeKind::Function
                    && types_.get(fd.type).parameters.size() == 2
                    && function_ids_.contains(fs))
                {
                    fsyms.push_back(fs);
                }
            };
            auto lr = lookup(scope, name_str, point);
            if (lr.status == Status::Valid)
            {
                for (auto fs : lr.symbols)
                {
                    consider(fs);
                }
            }
            std::set<TypeId>  visited;
            std::set<ScopeId> assoc_ns;
            associated_namespaces(lhs.expr.type, visited, assoc_ns);
            associated_namespaces(rhs.expr.type, visited, assoc_ns);
            for (auto ns : assoc_ns)
            {
                for (auto fs : scopes_.existing(ns, name_str))
                {
                    consider(fs);
                }
            }
            auto collect_rec = [&](TypeId tid)
            {
                if (types_.record(tid))
                {
                    if (auto hit = hidden_friends_.find(
                            {types_.get(types_.unqualify(tid)).entity, name_str}
                        );
                        hit != hidden_friends_.end())
                    {
                        for (auto fs : hit->second)
                        {
                            consider(fs);
                        }
                    }
                    auto nit = nominal_scopes_.find(
                        types_.get(types_.unqualify(tid)).entity
                    );
                    if (nit != nominal_scopes_.end())
                    {
                        if (auto nsp = scopes_.parent(nit->second))
                        {
                            for (auto fs : scopes_.existing(nsp, name_str))
                            {
                                consider(fs);
                            }
                        }
                    }
                }
            };
            collect_rec(lhs.expr.type);
            collect_rec(rhs.expr.type);
            for (auto t : visited)
            {
                collect_rec(t);
            }
            if (fsyms.empty() && tsums.empty())
            {
                return false;
            }
            std::array<Expr, 2>    bargs{lhs.expr, rhs.expr};
            std::vector<Candidate> cands;
            std::vector<SymbolId>  resolved;
            for (auto fsym : fsyms)
            {
                auto& ft = types_.get(scopes_.get(fsym).type);
                resolved.push_back(fsym);
                cands.push_back(
                    {.id          = resolved.size(),
                     .parameters  = ft.parameters,
                     .constraints = Status::Valid,
                     .variadic    = ft.variadic,
                     .templated   = false,
                     .defaults    = 0}
                );
            }
            std::string inst_failure;
            auto        best_trace = last_unwind_trace_;
            for (auto tsym : tsums)
            {
                auto saved_trace = last_unwind_trace_;
                try
                {
                    auto  inst = instantiate_function(tsym, bargs, {});
                    auto& ft   = types_.get(scopes_.get(inst).type);
                    if (ft.kind == TypeKind::Function
                        && ft.parameters.size() == 2
                        && function_ids_.contains(inst))
                    {
                        resolved.push_back(inst);
                        cands.push_back(
                            {.id          = resolved.size(),
                             .parameters  = ft.parameters,
                             .constraints = Status::Valid,
                             .variadic    = ft.variadic,
                             .templated   = true,
                             .defaults    = 0}
                        );
                    }
                }
                catch (Failure const& f)
                {
                    if (f.code() == Error::Budget)
                    {
                        throw;
                    }
                    if (inst_failure.empty()
                        || (best_trace.empty()
                            && f.code() != Error::NoCandidate)
                        || last_unwind_trace_.size() > best_trace.size())
                    {
                        inst_failure = f.what();
                        best_trace   = last_unwind_trace_;
                    }
                    else
                    {
                        last_unwind_trace_ = std::move(saved_trace);
                    }
                }
            }
            if (cands.empty())
            {
                if (!inst_failure.empty())
                {
                    last_binary_op_failure_ = inst_failure;
                    if (!best_trace.empty())
                    {
                        last_unwind_trace_ = std::move(best_trace);
                    }
                }
                return false;
            }
            auto sel = overload_with(
                types_,
                cands,
                bargs,
                [&](Expr e, TypeId to)
                {
                    return conversion_sequence(e, to);
                }
            );
            if (sel.status != Status::Valid)
            {
                last_binary_op_failure_ = std::string(
                    sel.error == Error::Ambiguous
                        ? "ambiguous overload"
                        : "no viable candidate among "
                              + std::to_string(cands.size()) + " overloads"
                );
                if (!inst_failure.empty())
                {
                    last_binary_op_failure_ += "; " + inst_failure;
                }
                return false;
            }
            last_binary_op_failure_.clear();
            auto                       fsym = resolved.at(sel.candidate - 1);
            auto&                      ft = types_.get(scopes_.get(fsym).type);
            std::array<EvalExpr, 2>    bvals{lhs, rhs};
            std::vector<std::uint32_t> regs;
            for (std::size_t i = 0; i < 2; ++i)
            {
                auto p = ft.parameters[i];
                if (types_.get(p).kind == TypeKind::Record)
                {
                    auto cv = conversion_sequence(bvals[i].expr, p);
                    require(cv.status, Error::Conversion);
                    auto rid =
                        cv.rank == ConversionRank::UserDefined
                            ? materialize_converting_record(b, bvals[i], p)
                            : record_source(b, bvals[i], p);
                    regs.push_back(b.objects.at(rid).address);
                }
                else
                {
                    regs.push_back(converted(b, bvals[i], p));
                }
            }
            if (!types_.reference(ft.element))
            {
                (void)ensure_complete_record(ft.element);
            }
            bool ret_rec = !types_.reference(ft.element)
                           && types_.get(ft.element).kind == TypeKind::Record;
            if (invert && ret_rec)
            {
                return false;
            }
            std::uint32_t sret_o = vm::invalid;
            if (ret_rec)
            {
                sret_o = temporary_object(b, ft.element);
                regs.push_back(b.objects.at(sret_o).address);
            }
            b.may_throw |= !ft.noexcept_;
            auto dst = hidden_call(b, function_ids_.at(fsym), regs);
            if (invert)
            {
                out = {
                    {types_.builtin(Builtin::Bool), Category::PRValue},
                    b.unary(vm::Op::Not, dst)
                };
            }
            else if (ret_rec)
            {
                arm_destructor(b, sret_o);
                b.temporaries.push_back(sret_o);
                out = object_expr(b, sret_o, ft.element, Category::PRValue);
                out.temporary_root = sret_o;
            }
            else if (types_.reference(ft.element))
            {
                auto rt  = types_.remove_reference(ft.element);
                auto cat = types_.get(ft.element).kind == TypeKind::LReference
                               ? Category::LValue
                               : Category::XValue;
                out = types_.record(rt)
                          ? object_expr(b, project_object(b, rt, dst), rt, cat)
                          : EvalExpr{{rt, cat}, vm::invalid, {}, dst};
            }
            else
            {
                out = {{ft.element, Category::PRValue}, dst};
            }
            return true;
        };
        return try_op(spelling, false)
               || (allow_ne_fallback && spelling == "operator!="
                   && try_op("operator==", true));
    }

    Session::EvalExpr Session::sequenced_root_expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto target = n;
        for (std::size_t i = 0; i < opt_.depth; ++i)
        {
            auto k   = tree.kids(target);
            auto sym = tree.get(target).symbol;
            if (k.size() == 1 && transparent_expression(sym))
            {
                target = k.front();
                continue;
            }
            if (sym == "primary-expression" && k.size() == 3
                && tree.spelling(k.front()) == "("
                && tree.spelling(k.back()) == ")")
            {
                target = k[1];
                continue;
            }
            break;
        }
        auto old = b.assignment_target;

        struct Restore
        {
            Builder& b;
            NodeId   old;

            ~Restore()
            {
                b.assignment_target = old;
            }
        } restore{b, old};

        b.assignment_target = target;
        return expression(tree, n, scope, b);
    }
}  // namespace light::sema
