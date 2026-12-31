// light::sema::Session - functions and statements.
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

    void Session::require_trivial_parameter(TypeId type)
    {
        Depth guard(*this);
        auto& t = types_.get(type);
        if (types_.reference(type) || contains(t.cv, CV::Volatile))
        {
            fail(
                Error::Unsupported,
                "reference or volatile member in record value parameter"
            );
        }
        if (t.kind == TypeKind::Array)
        {
            require_trivial_parameter(t.element);
            return;
        }
        if (t.kind != TypeKind::Record)
        {
            return;
        }
        auto r = types_.record(type);
        if (!r || r->is_union || r->traits.user_destructor)
        {
            fail(
                Error::Unsupported,
                "record value parameter requires trivial copy and destruction"
            );
        }
        if (abstract_record(type))
        {
            fail(Error::Type, "abstract value parameter");
        }
        if (auto it = record_operations_.find(t.entity);
            it != record_operations_.end()
            && std::ranges::any_of(
                it->second.constructors,
                [](auto const& c)
                {
                    return c.copy || c.move;
                }
            ))
        {
            fail(
                Error::Unsupported,
                "record value parameter requires implicit trivial copy"
            );
        }
        for (auto& base : r->bases)
        {
            require_trivial_parameter(base.type);
        }
        for (auto& member : r->members)
        {
            require_trivial_parameter(member.type);
        }
    }

    bool Session::body_is_coroutine(Tree& tree, NodeId body) const
    {
        if (!body)
        {
            return false;
        }
        std::vector<NodeId> stack{body};
        std::size_t         budget = opt_.max_region_nodes;
        while (!stack.empty())
        {
            if (!budget--)
            {
                break;
            }
            auto cur = stack.back();
            stack.pop_back();
            auto sym = tree.get(cur).symbol;
            if (sym == "lambda-expression")
            {
                continue;
            }
            if (sym == "await-expression" || sym == "yield-expression"
                || sym == "coroutine-return-statement")
            {
                return true;
            }
            if (sym == "Token")
            {
                auto tok = tree.get(cur).token;
                if (tok == Token::KwCoAwait || tok == Token::KwCoYield
                    || tok == Token::KwCoReturn)
                {
                    return true;
                }
            }
            for (auto kid : tree.kids(cur))
            {
                stack.push_back(kid);
            }
        }
        return false;
    }

    CoroutineInfo Session::begin_coroutine(
        SymbolId    sym,
        TypeId      return_type,
        Decl const& dec,
        Tree&       tree
    )
    {
        auto* rec = types_.record(return_type);
        if (!rec)
        {
            fail(
                Error::Type,
                "coroutine return type must be a complete class type"
            );
        }
        auto entity   = types_.get(return_type).entity;
        auto scope_it = nominal_scopes_.find(entity);
        if (scope_it == nominal_scopes_.end())
        {
            fail(Error::Type, "coroutine return type has no member scope");
        }
        auto ps = scopes_.existing(scope_it->second, "promise_type");
        if (ps.size() != 1)
        {
            fail(
                Error::Type,
                "coroutine return type must define a unique promise_type"
            );
        }
        auto& pdecl = scopes_.get(ps.front());
        if (pdecl.kind != NameKind::Type)
        {
            fail(Error::Type, "promise_type must denote a type");
        }
        auto  promise_type = types_.unqualify(pdecl.type);
        auto* prec         = types_.record(promise_type);
        if (!prec)
        {
            fail(
                Error::Type,
                "coroutine promise_type must be a complete class type"
            );
        }
        auto pentity    = types_.get(promise_type).entity;
        auto mit        = record_methods_.find(pentity);
        auto has_method = [&](std::string_view name) -> Method const*
        {
            if (mit == record_methods_.end())
            {
                return nullptr;
            }
            for (auto& m : mit->second)
            {
                if (m.name == name)
                {
                    return &m;
                }
            }
            return nullptr;
        };
        if (!has_method("get_return_object"))
        {
            fail(
                Error::Type,
                "coroutine promise_type missing get_return_object"
            );
        }
        if (!has_method("initial_suspend"))
        {
            fail(Error::Type, "coroutine promise_type missing initial_suspend");
        }
        if (!has_method("final_suspend"))
        {
            fail(Error::Type, "coroutine promise_type missing final_suspend");
        }
        if (!has_method("unhandled_exception"))
        {
            fail(
                Error::Type,
                "coroutine promise_type missing unhandled_exception"
            );
        }
        bool has_ret_void = has_method("return_void") != nullptr;
        bool has_ret_val  = has_method("return_value") != nullptr;
        if (has_ret_void && has_ret_val)
        {
            fail(
                Error::Type,
                "coroutine promise_type cannot declare both return_void and "
                "return_value"
            );
        }
        CoroutineInfo info;
        info.function            = sym;
        info.return_type         = return_type;
        info.promise_type        = promise_type;
        info.has_return_void     = has_ret_void;
        info.has_return_value    = has_ret_val;
        info.has_yield_value     = has_method("yield_value") != nullptr;
        info.has_await_transform = has_method("await_transform") != nullptr;
        auto align_up            = [](std::uint64_t v, std::uint64_t a)
        {
            return a <= 1 ? v : ((v + a - 1) / a) * a;
        };
        // Standard coroutine frame header: resume_fn (8), destroy_fn (8),
        // suspend_index (4).
        info.frame_fields.push_back(
            {"__resume_fn",
             types_.pointer(types_.builtin(Builtin::Void)),
             0,
             8,
             8,
             false,
             false}
        );
        info.frame_fields.push_back(
            {"__destroy_fn",
             types_.pointer(types_.builtin(Builtin::Void)),
             8,
             8,
             8,
             false,
             false}
        );
        info.frame_fields.push_back(
            {"__suspend_index",
             types_.builtin(Builtin::UInt),
             16,
             4,
             4,
             false,
             false}
        );
        std::uint64_t cur    = 20;
        info.frame_alignment = 8;
        std::uint64_t psize  = prec->layout.size ? prec->layout.size : 1;
        std::uint64_t palign =
            prec->layout.alignment ? prec->layout.alignment : 1;
        cur                  = align_up(cur, palign);
        info.promise_offset  = cur;
        info.frame_alignment = std::max(info.frame_alignment, palign);
        info.frame_fields.push_back(
            {"__promise", promise_type, cur, psize, palign, true, false}
        );
        cur += psize;
        for (std::size_t i = 0; i < dec.parameters.size(); ++i)
        {
            auto        pt = dec.parameters[i].type;
            std::string pname =
                dec.parameters[i].name_token
                    ? tree.identifier(dec.parameters[i].name_token)
                    : ("__param_" + std::to_string(i));
            std::uint64_t sz = 8, al = 8;
            if (!types_.reference(pt))
            {
                auto lay = object_layout(types_, pt);
                if (lay.size)
                {
                    sz = lay.size;
                    al = lay.alignment;
                }
            }
            cur                  = align_up(cur, al);
            info.frame_alignment = std::max(info.frame_alignment, al);
            info.frame_fields.push_back(
                {std::move(pname), pt, cur, sz, al, false, true}
            );
            cur += sz;
        }
        info.frame_size = align_up(cur, info.frame_alignment);
        return info;
    }

    CoroutineSuspendPoint Session::lower_suspend_point(
        Builder&                    b,
        TypeId                      awaitable_type,
        CoroutineSuspendPoint::Kind kind
    )
    {
        if (!active_coroutine_)
        {
            fail(Error::Type, "suspend point outside coroutine");
        }
        auto&  coro = *active_coroutine_;
        TypeId t    = types_.unqualify(types_.remove_reference(awaitable_type));
        bool   used_transform = false, used_co_await = false;
        if (kind == CoroutineSuspendPoint::Kind::Await
            && coro.has_await_transform)
        {
            auto mit =
                record_methods_.find(types_.get(coro.promise_type).entity);
            if (mit != record_methods_.end())
            {
                for (auto& m : mit->second)
                {
                    if (m.name == "await_transform")
                    {
                        t = types_.unqualify(types_.remove_reference(
                            types_.get(m.declaration.type).element
                        ));
                        used_transform = true;
                        break;
                    }
                }
            }
        }
        if (types_.record(t))
        {
            auto mit = record_methods_.find(types_.get(t).entity);
            if (mit != record_methods_.end())
            {
                for (auto& m : mit->second)
                {
                    if (m.name == "operatorco_await")
                    {
                        t = types_.unqualify(types_.remove_reference(
                            types_.get(m.declaration.type).element
                        ));
                        used_co_await = true;
                        break;
                    }
                }
            }
        }
        if (!types_.record(t))
        {
            fail(Error::Type, "awaiter must be a complete class type");
        }
        auto          mit     = record_methods_.find(types_.get(t).entity);
        Method const *m_ready = nullptr, *m_suspend = nullptr,
                     *m_resume = nullptr;
        if (mit != record_methods_.end())
        {
            for (auto& m : mit->second)
            {
                if (m.name == "await_ready")
                {
                    m_ready = &m;
                }
                else if (m.name == "await_suspend")
                {
                    m_suspend = &m;
                }
                else if (m.name == "await_resume")
                {
                    m_resume = &m;
                }
            }
        }
        if (!m_ready)
        {
            fail(Error::Type, "awaiter missing await_ready()");
        }
        if (!m_suspend)
        {
            fail(Error::Type, "awaiter missing await_suspend(...)");
        }
        if (!m_resume)
        {
            fail(Error::Type, "awaiter missing await_resume()");
        }
        auto ready_ret = types_.get(m_ready->declaration.type).element;
        if (!types_.arithmetic(ready_ret)
            && types_.get(ready_ret).kind != TypeKind::Pointer)
        {
            fail(
                Error::Type,
                "await_ready() must return bool-convertible type"
            );
        }
        auto resume_ret = types_.get(m_resume->declaration.type).element;
        CoroutineSuspendPoint sp;
        sp.state_index           = std::uint32_t(coro.suspend_points.size());
        sp.kind                  = kind;
        sp.awaiter_type          = t;
        sp.resume_type           = resume_ret;
        sp.has_await_transform   = used_transform;
        sp.has_operator_co_await = used_co_await;
        coro.suspend_points.push_back(sp);
        // Emit suspend-state marker in VM bytecode (non-constant runtime
        // coroutine suspend).
        (void)b;
        return sp;
    }

    void Session::spill_coroutine_local(std::string_view name, TypeId type)
    {
        if (!active_coroutine_)
        {
            return;
        }
        auto& coro     = *active_coroutine_;
        auto  align_up = [](std::uint64_t v, std::uint64_t a)
        {
            return a <= 1 ? v : ((v + a - 1) / a) * a;
        };
        std::uint64_t cur = coro.frame_fields.empty()
                                ? 0
                                : coro.frame_fields.back().offset
                                      + coro.frame_fields.back().size;
        std::uint64_t sz = 8, al = 8;
        if (!types_.reference(type))
        {
            auto lay = object_layout(types_, type);
            if (lay.size)
            {
                sz = lay.size;
                al = lay.alignment;
            }
        }
        cur                  = align_up(cur, al);
        coro.frame_alignment = std::max(coro.frame_alignment, al);
        coro.frame_fields.push_back(
            {std::string(name), type, cur, sz, al, false, false}
        );
        coro.frame_size = align_up(cur + sz, coro.frame_alignment);
    }

    void Session::finish_coroutine(SymbolId sym, CoroutineInfo&& info)
    {
        auto align_up = [](std::uint64_t v, std::uint64_t a)
        {
            return a <= 1 ? v : ((v + a - 1) / a) * a;
        };
        std::uint64_t end = info.frame_fields.empty()
                                ? 0
                                : info.frame_fields.back().offset
                                      + info.frame_fields.back().size;
        info.frame_size   = align_up(end, info.frame_alignment);
        info.lowered      = true;
        coroutines_[sym]  = std::move(info);
    }

    SymbolId Session::function(
        Tree&                 tree,
        NodeId                syntax,
        Decl                  dec,
        Spec                  spec,
        NodeId                body,
        ScopeId               scope,
        templates::InstanceId instance,
        SymbolId              primary
    )
    {
        if (!dec.name_token || types_.get(dec.type).kind != TypeKind::Function)
        {
            fail(Error::Type, "expected function declarator");
        }
        {
            auto& signature = types_.get(dec.type);
            auto  meta      = [&](TypeId t)
            {
                return types_.get(t).kind == TypeKind::MetaInfo;
            };
            if (primary ? immediate_functions_.contains(primary)
                        : files_.at(tree.get(syntax).span.file).active_consteval)
            {
                spec.immediate = true;
                spec.constant = false;
            }
            else if (spec.prefer_constant && !spec.immediate)
                spec.constant = true;
            if (!spec.immediate && (comptime_type(types_.remove_reference(signature.element))
                || std::ranges::any_of(signature.parameters,
                    [&](TypeId t) { return comptime_type(types_.remove_reference(t)); })))
                fail(Error::Type, "__luna_consteval_context types require a consteval function");
            if ((meta(signature.element)
                 || std::ranges::any_of(signature.parameters, meta))
                && !spec.immediate)
            {
                fail(
                    Error::Unsupported,
                    "reflection parameters and results require consteval in "
                    "this subset"
                );
            }
        }
        if ((spec.automatic && !body
             && types_.get(
                          types_.remove_reference(types_.get(dec.type).element)
                )
                        .kind
                    == TypeKind::Dependent)
            || spec.constinit_ || spec.typedef_
            || ((spec.external || spec.static_) && instance))
        {
            fail(
                Error::Unsupported,
                "function specifiers require additional declaration rules"
            );
        }
        bool literal = tree.get(dec.name_token).symbol == "literal-operator-id";
        bool is_op_fn =
            tree.get(dec.name_token).symbol == "operator-function-id";
        bool        placement = false;
        std::string op_name;
        if (is_op_fn)
        {
            auto  ots = tree.tokens(dec.name_token, 8);
            auto& sig = types_.get(dec.type);
            auto  ptr = types_.pointer(types_.builtin(Builtin::Void));
            if (ots.size() == 2 && tree.get(ots[1]).token == Token::KwNew
                && !instance && !scopes_.parent(scope) && !spec.immediate
                && !spec.static_ && !sig.variadic && sig.element == ptr
                && sig.parameters == std::vector<TypeId>{size_type(), ptr}
                && std::ranges::none_of(
                    dec.parameters,
                    [](auto& p)
                    {
                        return bool(p.default_expr) || p.pack;
                    }
                ))
            {
                placement = true;
                op_name   = "@placement-new";
            }
            else
            {
                op_name = "operator";
                for (std::size_t oi = 1; oi < ots.size(); ++oi)
                {
                    op_name += tree.spelling(ots[oi]);
                }
            }
        }
        if ((op_name == "operatordelete" || op_name == "operatordelete[]")
            && graph_->profile().version == ast::LanguageVersion::Cpp29Draft
            && !types_.get(dec.type).noexcept_
            && !tree.collect(syntax, "noexcept-specifier", opt_.max_region_nodes).empty())
            fail(Error::Type, "deallocation function cannot be potentially throwing");
        auto name = is_op_fn  ? op_name
                    : literal ? literal_operator_name(tree, dec.name_token)
                              : tree.identifier(dec.name_token);
        DiagFrameGuard diag_frame(
            *this,
            to_diag_span(tree, syntax),
            "in function '" + name + "'"
        );
        if (is_op_fn && !placement
            && (!scopes_.parent(scope) || namespace_scopes_.contains(scope)))
        {
            if (op_name != "operatornew" && op_name != "operatornew[]"
                && op_name != "operatordelete" && op_name != "operatordelete[]")
            {
                auto& sig           = types_.get(dec.type);
                if (sig.parameters.empty() || sig.parameters.size() > 2 || sig.variadic)
                    fail(Error::Type, "non-member operator requires one or two operands");
                bool  has_user_type = std::ranges::any_of(
                    sig.parameters,
                    [&](TypeId pt)
                    {
                        auto bt = types_.unqualify(types_.remove_reference(pt));
                        auto k  = types_.get(bt).kind;
                        return k == TypeKind::Record || k == TypeKind::Enum;
                    }
                );
                if (!has_user_type)
                {
                    fail(
                        Error::Type,
                        "non-member operator must have at least one parameter "
                        "of class or enumeration type"
                    );
                }
            }
        }
        if (literal)
        {
            if (instance
                || (scopes_.parent(scope)
                    && !namespace_scopes_.contains(scope)))
            {
                fail(
                    Error::Unsupported,
                    "literal operator requires namespace scope"
                );
            }
            auto sig = types_.get(dec.type);
            if (sig.variadic
                || (!types_.arithmetic(sig.element)
                    && types_.get(sig.element).kind != TypeKind::Record)
                || std::ranges::any_of(
                    dec.parameters,
                    [](auto& p)
                    {
                        return p.default_expr || p.pack;
                    }
                ))
            {
                fail(
                    Error::Unsupported,
                    "literal operator signature outside cooked scalar subset"
                );
            }
            bool valid = false;
            if (sig.parameters.size() == 1)
            {
                auto t = types_.get(sig.parameters.front());
                valid  = t.kind == TypeKind::Builtin
                         && (t.builtin == Builtin::ULongLong
                             || t.builtin == Builtin::LongDouble
                             || t.builtin == Builtin::Char
                             || t.builtin == Builtin::Char8
                             || t.builtin == Builtin::Char16
                             || t.builtin == Builtin::Char32
                             || t.builtin == Builtin::WChar);
                if (t.kind == TypeKind::Pointer)
                {
                    valid = t.element
                            == types_.qualify(
                                types_.builtin(Builtin::Char),
                                CV::Const
                            );
                }
            }
            else if (sig.parameters.size() == 2)
            {
                auto p = types_.get(sig.parameters.front());
                if (p.kind == TypeKind::Pointer)
                {
                    auto t = types_.get(p.element);
                    valid  = t.kind == TypeKind::Builtin && t.cv == CV::Const
                             && (t.builtin == Builtin::Char
                                 || t.builtin == Builtin::Char8
                                 || t.builtin == Builtin::Char16
                                 || t.builtin == Builtin::Char32
                                 || t.builtin == Builtin::WChar)
                             && sig.parameters[1] == size_type();
                }
            }
            if (!valid)
            {
                fail(
                    Error::Unsupported,
                    "literal operator parameter signature outside supported "
                    "subset"
                );
            }
        }
        if (spec.static_ && name == "main" && !scopes_.parent(scope))
        {
            fail(Error::Type, "main cannot have internal linkage");
        }
        check_template_shadow(name);
        auto     point    = tree.get(dec.name_token).span.range.end();
        auto     decl_end = body ? tree.get(body).span.range.begin
                                 : tree.get(syntax).span.range.end();
        SymbolId sym{};
        for (auto old : scopes_.existing(scope, name))
        {
            auto& d = scopes_.get(old);
            if (d.kind == NameKind::Template && d.function_template)
            {
                continue;
            }
            if (d.kind != NameKind::Function)
            {
                fail(
                    Error::Type,
                    "function conflicts with existing declaration"
                );
            }
            if (d.type == dec.type)
            {
                if (d.declaring_scope != scope)
                {
                    fail(
                        Error::Unsupported,
                        "redeclaration of imported function"
                    );
                }
                auto& m = files_.at(tree.get(syntax).span.file).module;
                if (m.declaration && d.point < m.purview_begin && !instance)
                {
                    fail(
                        Error::Unsupported,
                        files_.at(tree.get(syntax).span.file).active_exported
                            ? "export redeclaration across global module fragment"
                            : "function redeclaration across global module fragment"
                    );
                }
                sym = old;
                break;
            }
        }
        auto contracts = tree.direct(syntax, "function-contract-specifier-seq");
        if (contracts && (!body || instance || literal || sym))
        {
            fail(
                Error::Unsupported,
                "contracts currently require first ordinary function definition"
            );
        }
        if (sym && contract_functions_.contains(sym))
        {
            fail(
                Error::Unsupported,
                "contract redeclaration requires equivalence checking"
            );
        }
        auto          flags = std::pair{spec.constant, spec.immediate};
        std::uint32_t id;
        if (sym)
        {
            if (spec.static_ && !function_internal_linkage_.at(sym))
            {
                fail(Error::Type, "static redeclaration of external function");
            }
            if (function_specifiers_.at(sym) != flags)
            {
                fail(
                    Error::Type,
                    "inconsistent constexpr/consteval redeclaration"
                );
            }
            if (body && defined_functions_.contains(sym))
            {
                fail(Error::Type, "duplicate function definition");
            }
            id = function_ids_.at(sym);
        }
        else
        {
            auto    decl_scope = scope;
            ScopeId sym_scope{};
            if (primary && ast_function_templates_.contains(primary))
            {
                sym_scope = scopes_.create(
                    tree.get(syntax).span.file,
                    scopes_.parent(scope)
                );
                decl_scope = sym_scope;
            }
            sym = scopes_.declare(
                decl_scope,
                {name,
                 NameKind::Function,
                 dec.type,
                 annotation_node(syntax),
                 tree.get(syntax).span.file,
                 std::max(point, decl_end)}
            );
            if (sym_scope)
            {
                scopes_.close(sym_scope);
            }
            id = function_slot(sym, spec.constant || spec.immediate);
            function_specifiers_.emplace(sym, flags);
            function_internal_linkage_.emplace(sym, spec.static_);
            if (spec.immediate)
            {
                immediate_functions_.insert(sym);
            }
            if (contracts)
            {
                contract_functions_.insert(sym);
            }
        }
        if (spec.prefer_constant) preferred_functions_.insert(sym);
        if (spec.always_inline) required_inline_.insert(id);
        if (spec.c_linkage)
        {
            c_linkage_symbols_.insert(sym);
        }
        if (spec.dllimport)
        {
            dllimport_symbols_.insert(sym);
        }
        if (spec.dllexport)
        {
            dllexport_symbols_.insert(sym);
        }
        if (!instance && primary)
        {
            instance_primaries_.emplace(sym, primary);
        }
        if (!instance
            && (function_defaults_.contains(sym)
                || function_default_exprs_.contains(sym)
                || std::ranges::any_of(
                    dec.parameters,
                    [](Param const& p)
                    {
                        return bool(p.default_expr);
                    }
                )))
        {
            auto& defaults = function_defaults_[sym];
            auto& exprs    = function_default_exprs_[sym];
            auto& params   = types_.get(dec.type).parameters;
            if (defaults.empty())
            {
                defaults.resize(params.size());
            }
            if (exprs.empty())
            {
                exprs.resize(params.size());
            }
            if (defaults.size() != params.size()
                || dec.parameters.size() != params.size())
            {
                fail(Error::Conflict, "default argument arity");
            }
            std::set<std::string> names;
            for (auto& p : dec.parameters)
            {
                if (p.name_token)
                {
                    names.insert(tree.identifier(p.name_token));
                }
            }
            for (std::size_t i = 0; i < params.size(); ++i)
            {
                auto node = dec.parameters[i].default_expr;
                if (!node)
                {
                    continue;
                }
                if (defaults[i] || exprs[i].first)
                {
                    fail(Error::Type, "default argument already specified");
                }
                // The parameter scope hides enclosing declarations even if a
                // default argument is never used. A bare parameter expression
                // would odr-use it, unlike an unevaluated sizeof expression.
                auto tokens = tree.tokens(node, opt_.max_region_nodes);
                if (tokens.size() == 1)
                {
                    auto token = tokens.front();
                    if (tree.get(token).token == Token::Identifier)
                    {
                        auto identifier = tree.identifier(token);
                        for (std::size_t j = 0; j <= i; ++j)
                        {
                            auto name = dec.parameters[j].name_token;
                            if (name && tree.identifier(name) == identifier)
                                fail(Error::Type, "default argument uses a function parameter");
                        }
                    }
                    if (tree.get(token).token == Token::KwNullptr && types_.arithmetic(params[i]))
                        fail(Error::Conversion, "nullptr cannot initialize an arithmetic parameter");
                }
                exprs[i] = {node, scope};
                if (types_.arithmetic(params[i])
                    && !tree.direct(node, "braced-init-list")
                    && tree.collect(node, "function-call-expression", 2)
                           .empty())
                {
                    try
                    {
                        Builder        db(opt_.lowering);
                        FullExpression full(*this, db);
                        auto           val = expression(tree, node, scope, db);
                        auto           reg = converted(db, val, params[i]);
                        full.finish();
                        auto result = evaluate(std::move(db), reg);
                        if (result.status == Status::Valid
                            && (std::holds_alternative<Integer>(result.value)
                                || std::holds_alternative<Floating>(
                                    result.value
                                )))
                        {
                            defaults[i] = result.value;
                        }
                    }
                    catch (...)
                    {}
                }
            }
            bool seen = false;
            for (std::size_t i = 0; i < params.size(); ++i)
            {
                if (defaults[i] || exprs[i].first)
                {
                    seen = true;
                }
                else if (seen)
                {
                    fail(Error::Type, "missing trailing default argument");
                }
            }
        }
        publish_type(syntax, dec.type);
        publish_type(dec.name_token, dec.type);
        publish(
            dec.name_token,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(sym).syntax)
        );
        if (!body)
        {
            if (is_std_meta_intrinsic_scope(tree.get(syntax).span.file, scope))
            {
                bind_std_meta_function(sym, dec.type, name);
            }
            if (defined_functions_.contains(sym))
            {
                return sym;
            }
            auto& f        = types_.get(dec.type);
            bool  fwd_sret = types_.get(f.element).kind == TypeKind::Record;
            std::uint32_t arity =
                std::uint32_t(f.parameters.size()) + (fwd_sret ? 1u : 0u);
            functions_[id] = {
                std::max<std::uint32_t>(1, arity),
                arity,
                false,
                {{.op = vm::Op::NonConstant}}
            };
            std::vector<TypeId> ps = f.parameters;
            if (fwd_sret)
            {
                ps.push_back(types_.pointer(f.element));
            }
            function_params_[id] = std::move(ps);
            function_returns_[id] =
                fwd_sret ? types_.builtin(Builtin::Void) : f.element;
            return sym;
        }
        std::map<NodeId, TypeId>         deduced_closure_cache;
        std::optional<ClosureCacheGuard> closure_cache_guard;

        struct FnCtxGuard
        {
            Session&                        s;
            std::pair<ScopeId, std::string> old;

            ~FnCtxGuard()
            {
                s.active_function_ctx_ = std::move(old);
            }
        } fn_ctx_guard{*this, active_function_ctx_};

        {
            ScopeId encl = scope;
            while (encl && !namespace_scopes_.contains(encl)
                   && scopes_.parent(encl))
            {
                encl = scopes_.parent(encl);
            }
            active_function_ctx_ = {encl, name};
        }
        {
            auto& init_sig = types_.get(dec.type);
            bool  deduced_return =
                body && !body_is_coroutine(tree, body)
                && types_.get(types_.remove_reference(init_sig.element)).kind
                       == TypeKind::Dependent;
            if (deduced_return)
            {
                closure_cache_guard.emplace(*this, deduced_closure_cache);
                auto compound     = tree.direct(body, "compound-statement"),
                     function_try = tree.direct(body, "function-try-block");
                if (tree.kids(body).size() != 1 || (!compound && !function_try))
                {
                    fail(
                        Error::Unsupported,
                        "deduced return requires compound body"
                    );
                }
                auto trial_scope =
                    scopes_.create(tree.get(syntax).span.file, scope);
                Builder tb(opt_.lowering);
                tb.immediate_context = spec.immediate;
                tb.parameters        = std::uint32_t(dec.parameters.size());
                for (std::size_t i = 0; i < dec.parameters.size(); ++i)
                {
                    (void)tb.reg();
                }
                tb.object_scopes.emplace_back();
                for (std::size_t i = 0; i < dec.parameters.size(); ++i)
                {
                    auto p   = dec.parameters[i];
                    auto reg = std::uint32_t(i);
                    if (!p.name_token)
                    {
                        continue;
                    }
                    auto token    = tree.get(p.name_token);
                    auto adjusted = init_sig.parameters[i];
                    auto declared =
                        types_.reference(p.type)
                            ? p.type
                            : types_.qualify(adjusted, types_.get(p.type).cv);
                    auto parameter = scopes_.declare(
                        trial_scope,
                        {tree.identifier(p.name_token),
                         NameKind::Variable,
                         declared,
                         annotation_node(p.syntax),
                         token.span.file,
                         token.span.range.end()}
                    );
                    if (types_.reference(declared))
                    {
                        auto base = types_.remove_reference(declared);
                        if (types_.record(base))
                        {
                            tb.record_locals.emplace(
                                parameter,
                                project_object(tb, base, reg)
                            );
                        }
                        else
                        {
                            tb.reference_locals.emplace(parameter, reg);
                        }
                    }
                    else if (types_.get(declared).kind == TypeKind::Record)
                    {
                        auto dest = allocate_object(tb, declared);
                        tb.record_locals.emplace(parameter, dest);
                        tb.object_scopes.back().emplace_back(dest, true);
                    }
                    else
                    {
                        tb.locals.emplace(parameter, reg);
                    }
                }
                RuntimePackGuard trial_runtime_guard{*this};
                if (dec.expanded_pack)
                {
                    auto p     = *dec.expanded_pack;
                    auto first = std::ranges::find_if(
                        dec.parameters,
                        [&](auto& x)
                        {
                            return x.syntax == p.syntax;
                        }
                    );
                    auto offset = std::size_t(first - dec.parameters.begin());
                    SymbolId pack_symbol{};
                    if (p.name_token)
                    {
                        auto token  = tree.get(p.name_token);
                        pack_symbol = scopes_.declare(
                            trial_scope,
                            {tree.identifier(p.name_token),
                             NameKind::Variable,
                             p.type,
                             annotation_node(p.syntax),
                             token.span.file,
                             token.span.range.end()}
                        );
                        trial_runtime_guard.id = pack_symbol;
                    }
                    RuntimePack pack{&tb, std::uint32_t(offset), {}};
                    for (std::size_t i = offset; i < dec.parameters.size(); ++i)
                    {
                        auto declared =
                            types_.reference(dec.parameters[i].type)
                                ? dec.parameters[i].type
                                : types_.qualify(
                                      init_sig.parameters[i],
                                      types_.get(dec.parameters[i].type).cv
                                  );
                        auto base = types_.remove_reference(declared);
                        pack.types.push_back(base);
                        auto preg = std::uint32_t(i);
                        if (types_.reference(declared))
                        {
                            if (types_.record(base))
                            {
                                pack.objects.push_back(
                                    project_object(tb, base, preg)
                                );
                                pack.addresses.push_back(preg);
                            }
                            else
                            {
                                pack.objects.push_back(vm::invalid);
                                pack.addresses.push_back(preg);
                            }
                        }
                        else if (types_.record(base))
                        {
                            pack.objects.push_back(
                                project_object(tb, base, preg)
                            );
                            pack.addresses.push_back(preg);
                        }
                        else
                        {
                            auto loc  = allocate_object(tb, base);
                            auto addr = tb.objects.at(loc).address;
                            tb.emit(
                                {.op = vm::Op::Store, .a = addr, .b = preg}
                            );
                            tb.object_scopes.back().emplace_back(addr);
                            pack.objects.push_back(vm::invalid);
                            pack.addresses.push_back(addr);
                        }
                    }
                    if (pack_symbol)
                    {
                        runtime_packs_.emplace(pack_symbol, std::move(pack));
                    }
                }
                FunctionContext tf{
                    init_sig.element,
                    tb,
                    {},
                    spec.constant || spec.immediate
                };
                tf.deducing_return = true;
                tf.decltype_auto   = dec.decltype_auto || spec.decltype_auto;
                {
                    SuppressPublish sp_guard(*this);
                    if (function_try)
                    {
                        try_statement(tree, function_try, trial_scope, tf);
                    }
                    else
                    {
                        statement(tree, compound, trial_scope, tf);
                    }
                }
                scopes_.close(trial_scope);
                TypeId concrete_ret = tf.deduced_return_type
                                          ? tf.deduced_return_type
                                          : types_.builtin(Builtin::Void);
                dec.type            = types_.function(
                    concrete_ret,
                    init_sig.parameters,
                    init_sig.variadic,
                    init_sig.noexcept_
                );
                if (scopes_.get(sym).type != dec.type)
                {
                    auto& mutable_decl =
                        const_cast<Declaration&>(scopes_.get(sym));
                    mutable_decl.type = dec.type;
                }
            }
        }
        auto& signature    = types_.get(dec.type);
        bool  is_coroutine = body && body_is_coroutine(tree, body);
        bool  has_sret =
            !is_coroutine
            && types_.get(signature.element).kind == TypeKind::Record;
        if (instance)
        {
            if (!primary || !function_instances_.emplace(instance, sym).second
                || !instance_primaries_.emplace(sym, primary).second
                || !building_instances_.insert(sym).second)
            {
                fail(Error::Conflict, "duplicate specialization reservation");
            }
            auto arity     = std::uint32_t(signature.parameters.size())
                             + (has_sret ? 1u : 0u);
            functions_[id] = {
                std::max(1u, arity),
                arity,
                true,
                {{.op = vm::Op::Unsupported}}
            };
        }
        if (is_coroutine)
        {
            if (spec.constant || spec.immediate)
            {
                fail(Error::Type, "coroutine cannot be constexpr or consteval");
            }
            if (name == "main")
            {
                fail(Error::Type, "main cannot be a coroutine");
            }
        }
        if (signature.parameters.size() != dec.parameters.size())
        {
            fail(Error::Unsupported, "unsupported function signature");
        }
        auto supported_ref = [&](TypeId t)
        {
            auto  base = types_.remove_reference(t);
            auto& x    = types_.get(base);
            return types_.arithmetic(base) || x.kind == TypeKind::Pointer
                   || x.kind == TypeKind::Enum || x.builtin == Builtin::Nullptr
                   || x.kind == TypeKind::Record || x.kind == TypeKind::Function
                   || x.kind == TypeKind::Array;
        };
        if (types_.reference(signature.element)
            && !supported_ref(signature.element))
        {
            fail(Error::Unsupported, "unsupported function reference result");
        }
        if (body && tree.direct(body, "deleted-function-body"))
        {
            if (auto dfb = tree.direct(body, "deleted-function-body"))
            {
                if (auto ustr = tree.direct(dfb, "unevaluated-string"))
                {
                    (void)string_data(tree, ustr, true);
                }
            }
            {
                std::vector<TypeId> ps;
                for (auto pt : signature.parameters)
                {
                    ps.push_back(
                        types_.get(pt).kind == TypeKind::Record
                            ? types_.pointer(pt)
                            : pt
                    );
                }
                if (has_sret)
                {
                    ps.push_back(types_.pointer(signature.element));
                }
                function_params_[id]  = std::move(ps);
                function_returns_[id] = has_sret ? types_.builtin(Builtin::Void)
                                                 : signature.element;
            }
            deleted_functions_.insert(sym);
            publish_type(syntax, dec.type);
            return sym;
        }
        auto function_scope = scopes_.create(tree.get(syntax).span.file, scope);
        Builder b(opt_.lowering);
        b.immediate_context = spec.immediate;
        b.runtime_body = !spec.immediate;
        b.parameters =
            std::uint32_t(dec.parameters.size()) + (has_sret ? 1u : 0u);
        for (std::size_t i = 0; i < dec.parameters.size(); ++i)
        {
            (void)b.reg();
        }
        std::uint32_t sret_reg = has_sret ? b.reg() : vm::invalid;
        {
            std::vector<TypeId> ps;
            for (auto pt : signature.parameters)
            {
                ps.push_back(
                    types_.get(pt).kind == TypeKind::Record ? types_.pointer(pt)
                                                            : pt
                );
            }
            if (has_sret)
            {
                ps.push_back(types_.pointer(signature.element));
            }
            function_params_[id] = std::move(ps);
            function_returns_[id] =
                has_sret ? types_.builtin(Builtin::Void) : signature.element;
        }
        b.object_scopes.emplace_back();
        if (signature.noexcept_)
        {
            b.emit({.op = vm::Op::NoexceptBoundary});
        }
        for (std::size_t i = 0; i < dec.parameters.size(); ++i)
        {
            auto p        = dec.parameters[i];
            auto reg      = std::uint32_t(i);
            auto adjusted = signature.parameters[i];
            if (!p.name_token)
            {
                continue;
            }
            auto token = tree.get(p.name_token);
            auto declared =
                types_.reference(p.type)
                    ? p.type
                    : types_.qualify(adjusted, types_.get(p.type).cv);
            auto pname = tree.identifier(p.name_token);
            check_template_shadow(pname);
            auto parameter = scopes_.declare(
                function_scope,
                {std::move(pname),
                 NameKind::Variable,
                 declared,
                 annotation_node(p.syntax),
                 token.span.file,
                 token.span.range.end()}
            );
            if (types_.reference(declared))
            {
                if (!supported_ref(declared))
                {
                    fail(
                        Error::Unsupported,
                        "unsupported function reference parameter"
                    );
                }
                auto base = types_.remove_reference(declared);
                if (types_.record(base))
                {
                    b.record_locals.emplace(
                        parameter,
                        project_object(b, base, reg)
                    );
                }
                else
                {
                    b.reference_locals.emplace(parameter, reg);
                }
            }
            else if (types_.get(declared).kind == TypeKind::Record)
            {
                if (abstract_record(declared))
                {
                    fail(Error::Type, "abstract value parameter");
                }
                auto source      = project_object(b, declared, reg);
                auto dest        = allocate_object(b, declared);
                bool moved_param = false;
                if (auto* rr = types_.record(declared);
                    rr && rr->traits.user_constructor)
                {
                    if (auto oit = record_operations_.find(
                            types_.get(declared).entity
                        );
                        oit != record_operations_.end())
                    {
                        bool copy_usable = false, move_usable = false;
                        for (auto& mc : oit->second.constructors)
                        {
                            if (mc.copy && !mc.deleted())
                            {
                                copy_usable = true;
                            }
                            if (mc.move && !mc.deleted())
                            {
                                move_usable = true;
                            }
                        }
                        if (!copy_usable && move_usable)
                        {
                            mark_lifetime(b, dest);
                            copy_or_move_record(
                                b,
                                dest,
                                object_expr(
                                    b,
                                    source,
                                    declared,
                                    Category::XValue
                                ),
                                oit->second,
                                {}
                            );
                            moved_param = true;
                        }
                    }
                }
                if (!moved_param)
                {
                    copy_initialize_aggregate(b, dest, source);
                }
                b.record_locals.emplace(parameter, dest);
                b.object_scopes.back().emplace_back(dest, true);
            }
            else if (
                !dec.expanded_pack
                && (types_.arithmetic(declared)
                    || types_.get(declared).kind == TypeKind::Pointer
                    || types_.get(declared).kind == TypeKind::Enum
                    || types_.get(declared).builtin == Builtin::Nullptr)
            )
            {
                auto local   = allocate_object(b, declared);
                auto address = b.objects.at(local).address;
                b.emit(
                    {.op  = vm::Op::Store,
                     .a   = address,
                     .b   = reg,
                     .aux = contains(types_.get(declared).cv, CV::Volatile)
                                ? 1u
                                : 0u}
                );
                b.reference_locals.emplace(parameter, address);
                b.object_scopes.back().emplace_back(address);
            }
            else
            {
                b.locals.emplace(parameter, reg);
            }
            publish_type(p.syntax, declared);
            publish_type(p.name_token, declared);
        }
        RuntimePackGuard runtime_guard{*this};
        if (dec.expanded_pack)
        {
            auto p     = *dec.expanded_pack;
            auto first = std::ranges::find_if(
                dec.parameters,
                [&](auto& x)
                {
                    return x.syntax == p.syntax;
                }
            );
            auto     offset = std::size_t(first - dec.parameters.begin());
            SymbolId pack_symbol{};
            if (p.name_token)
            {
                auto token = tree.get(p.name_token);
                auto pname = tree.identifier(p.name_token);
                check_template_shadow(pname);
                pack_symbol = scopes_.declare(
                    function_scope,
                    {std::move(pname),
                     NameKind::Variable,
                     p.type,
                     annotation_node(p.syntax),
                     token.span.file,
                     token.span.range.end()}
                );
                runtime_guard.id = pack_symbol;
            }
            RuntimePack pack{&b, std::uint32_t(offset), {}};
            for (std::size_t i = offset; i < dec.parameters.size(); ++i)
            {
                auto declared = types_.reference(dec.parameters[i].type)
                                    ? dec.parameters[i].type
                                    : types_.qualify(
                                          signature.parameters[i],
                                          types_.get(dec.parameters[i].type).cv
                                      );
                auto base     = types_.remove_reference(declared);
                pack.types.push_back(base);
                auto preg = std::uint32_t(i);
                if (types_.reference(declared))
                {
                    if (types_.record(base))
                    {
                        pack.objects.push_back(project_object(b, base, preg));
                        pack.addresses.push_back(preg);
                    }
                    else
                    {
                        pack.objects.push_back(vm::invalid);
                        pack.addresses.push_back(preg);
                    }
                }
                else if (types_.record(base))
                {
                    pack.objects.push_back(project_object(b, base, preg));
                    pack.addresses.push_back(preg);
                }
                else
                {
                    auto loc  = allocate_object(b, base);
                    auto addr = b.objects.at(loc).address;
                    b.emit({.op = vm::Op::Store, .a = addr, .b = preg});
                    b.object_scopes.back().emplace_back(addr);
                    pack.objects.push_back(vm::invalid);
                    pack.addresses.push_back(addr);
                }
                if (i - offset >= 0x100000u)
                {
                    fail(Error::Budget, "pack annotation budget");
                }
                publish(
                    p.syntax,
                    PackElementType(std::uint32_t(i - offset)),
                    st::Value::node(type_node(base))
                );
            }
            publish(p.syntax, PackLength, st::Value::u64(pack.types.size()));
            if (pack_symbol
                && !runtime_packs_.emplace(pack_symbol, std::move(pack)).second)
            {
                fail(Error::Conflict, "duplicate runtime parameter pack");
            }
        }
        auto compound     = tree.direct(body, "compound-statement"),
             function_try = tree.direct(body, "function-try-block");
        if (tree.kids(body).size() != 1 || (!compound && !function_try))
        {
            fail(Error::Unsupported, "constructor/defaulted function body");
        }
        FunctionContext f{
            signature.element,
            b,
            {},
            spec.constant || spec.immediate
        };
        if (has_sret)
        {
            f.sret_object = project_object(b, signature.element, sret_reg);
        }
        if (contracts)
        {
            if (function_try || dec.expanded_pack
                || types_.reference(signature.element)
                || (!types_.is_void(signature.element)
                    && !types_.arithmetic(signature.element)
                    && types_.get(signature.element).kind != TypeKind::Pointer))
            {
                fail(
                    Error::Unsupported,
                    "contract function requires ordinary scalar/void result "
                    "and compound body"
                );
            }
            for (auto entry : tree.collect(
                     contracts,
                     "function-contract-specifier",
                     opt_.max_region_nodes
                 ))
            {
                auto pre  = tree.direct(entry, "precondition-specifier"),
                     post = tree.direct(entry, "postcondition-specifier");
                if (pre)
                {
                    contract_assertion(tree, pre, function_scope, b);
                }
                else if (post)
                {
                    auto result = tree.direct(post, "result-name-introducer");
                    if (result && types_.is_void(signature.element))
                    {
                        fail(Error::Type, "void function cannot name a result");
                    }
                    auto pred = tree.direct(post, "conditional-expression");
                    if (!pred)
                    {
                        fail(
                            Error::Conflict,
                            "missing postcondition predicate"
                        );
                    }
                    for (auto p : dec.parameters)
                    {
                        if (p.name_token && !types_.reference(p.type)
                            && (!contains(types_.get(p.type).cv, CV::Const)
                                || types_.get(p.type).kind == TypeKind::Array
                                || types_.get(p.type).kind
                                       == TypeKind::Function))
                        {
                            for (auto tok :
                                 tree.tokens(pred, opt_.max_region_nodes))
                            {
                                if (tree.get(tok).token == Token::Identifier
                                    && tree.identifier(tok)
                                           == tree.identifier(p.name_token))
                                {
                                    fail(
                                        Error::Type,
                                        "postcondition parameter must be const "
                                        "or a reference"
                                    );
                                }
                            }
                        }
                    }
                    f.posts.push_back(post);
                }
                else
                {
                    fail(
                        Error::Conflict,
                        "unknown function contract specifier"
                    );
                }
            }
            if (!f.posts.empty() && !types_.is_void(signature.element))
            {
                f.result_reg = b.reg();
            }
        }
        std::optional<CoroutineInfo> coro_info;

        struct CoroGuard
        {
            Session&                   s;
            CoroutineInfo*             old;
            std::vector<std::uint32_t> old_edges;

            ~CoroGuard()
            {
                s.active_coroutine_         = old;
                s.active_coro_return_edges_ = std::move(old_edges);
            }
        } coro_guard{
            *this,
            active_coroutine_,
            std::move(active_coro_return_edges_)
        };

        if (is_coroutine)
        {
            coro_info = begin_coroutine(sym, signature.element, dec, tree);
            active_coroutine_ = &*coro_info;
            active_coro_return_edges_.clear();
            // Lower initial_suspend() as suspend point 0.
            auto mit = record_methods_.find(
                types_.get(coro_info->promise_type).entity
            );
            TypeId init_await_t{};
            for (auto& m : mit->second)
            {
                if (m.name == "initial_suspend")
                {
                    init_await_t = types_.get(m.declaration.type).element;
                    break;
                }
            }
            (void)lower_suspend_point(
                b,
                init_await_t,
                CoroutineSuspendPoint::Kind::Initial
            );
        }
        if (function_try)
        {
            if (tree.direct(function_try, "ctor-initializer"))
            {
                fail(
                    Error::Type,
                    "constructor initializer in ordinary function try block"
                );
            }
            try_statement(tree, function_try, function_scope, f);
        }
        else
        {
            statement(tree, compound, function_scope, f);
        }
        for (auto& pg : f.pending_gotos)
        {
            auto git = f.goto_labels.find(pg.target);
            if (git == f.goto_labels.end())
            {
                fail(Error::Type, "use of undeclared goto label");
            }
            b.code[pg.jump_pc].aux = git->second.first;
        }
        if (is_coroutine)
        {
            auto final_epilogue = b.pc();
            for (auto edge : active_coro_return_edges_)
            {
                b.code[edge].aux = final_epilogue;
            }
            // Lower final_suspend() as the final suspend point.
            auto mit = record_methods_.find(
                types_.get(coro_info->promise_type).entity
            );
            TypeId final_await_t{};
            for (auto& m : mit->second)
            {
                if (m.name == "final_suspend")
                {
                    final_await_t = types_.get(m.declaration.type).element;
                    break;
                }
            }
            (void)lower_suspend_point(
                b,
                final_await_t,
                CoroutineSuspendPoint::Kind::Final
            );
            cleanup(b, 0);
            b.emit({.op = vm::Op::NonConstant});
            finish_coroutine(sym, std::move(*coro_info));
        }
        else if (f.posts.empty())
        {
            cleanup(b, 0);
            if (types_.is_void(signature.element) || has_sret)
            {
                b.emit({.op = vm::Op::ReturnVoid});
            }
            else if (
                name == "main"
                && signature.element == types_.builtin(Builtin::Int)
            )
            {
                b.emit(
                    {.op = vm::Op::Return,
                     .a  = b.integer(
                         Integer::make(
                             types_.integral(signature.element)->format,
                             0
                         )
                     )}
                );
            }
            else
            {
                b.emit({.op = vm::Op::NonConstant});
            }
        }
        else
        {
            // All explicit normal returns converge here after body cleanup.
            // Fallthrough is normal only for void and main; parameters are
            // still live throughout the postcondition epilogue.
            if (types_.is_void(signature.element))
            {
            }
            else if (
                name == "main"
                && signature.element == types_.builtin(Builtin::Int)
            )
            {
                b.move(
                    f.result_reg,
                    b.integer(
                        Integer::make(
                            types_.integral(signature.element)->format,
                            0
                        )
                    )
                );
            }
            else
            {
                b.emit({.op = vm::Op::NonConstant});
            }
            auto epilogue = b.pc();
            for (auto edge : f.post_edges)
            {
                b.code[edge].aux = epilogue;
            }
            for (auto post : f.posts)
            {
                auto inner =
                    scopes_.create(tree.get(post).span.file, function_scope);
                if (auto intro = tree.direct(post, "result-name-introducer"))
                {
                    auto ident = tree.direct(intro, "attributed-identifier");
                    if (!ident || tree.direct(ident, "attribute-specifier-seq"))
                    {
                        fail(Error::Unsupported, "attributed result binding");
                    }
                    auto tok  = tree.simple_identifier(ident);
                    auto type = types_.qualify(signature.element, CV::Const);
                    auto id   = scopes_.declare(
                        inner,
                        {tree.identifier(tok),
                         NameKind::Variable,
                         type,
                         annotation_node(intro),
                         tree.get(tok).span.file,
                         tree.get(tok).span.range.end()}
                    );
                    b.locals.emplace(id, f.result_reg);
                    publish_type(intro, signature.element);
                    publish_type(tok, type);
                    publish(
                        tok,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(intro))
                    );
                }
                contract_assertion(tree, post, inner, b);
                scopes_.close(inner);
            }
            cleanup(b, 0);
            if (types_.is_void(signature.element))
            {
                b.emit({.op = vm::Op::ReturnVoid});
            }
            else
            {
                b.emit({.op = vm::Op::Return, .a = f.result_reg});
            }
        }
        b.object_scopes.pop_back();
        scopes_.close(function_scope);
        functions_[id] = std::move(b).finish(f.constant);
        defined_functions_.insert(sym);
        if (instance)
        {
            building_instances_.erase(sym);
        }
        ++stats_.functions;
        return sym;
    }

    void Session::static_assertion(Tree& tree, NodeId n, ScopeId scope)
    {
        auto expr = tree.direct(n, "constant-expression");
        if (!expr)
        {
            fail(Error::Conflict, "missing static assertion condition");
        }
        std::string message = "static assertion failed";
        if (auto tail = tree.direct(n, "static-assert-tail"))
        {
            auto msg = tree.direct(tail, "static_assert-message");
            auto literal =
                msg ? tree.direct(msg, "unevaluated-string") : NodeId{};
            if (literal)
            {
                auto data = string_data(tree, literal, true);
                if (!data.bytes.empty())
                {
                    message += ": ";
                    for (unsigned char c : data.bytes)
                    {
                        if (c == 0)
                        {
                            message += "\\0";
                        }
                        else
                        {
                            message += char(c);
                        }
                    }
                }
            }
            else if (msg)
            {
                NodeId mexpr = msg;
                if (auto kids = tree.kids(msg); kids.size() == 1)
                {
                    mexpr = kids.front();
                }
                Builder mb(opt_.lowering);
                mb.immediate_context = true;
                mb.object_scopes.emplace_back();
                FullExpression mfull(*this, mb);
                auto           mx = expression(tree, mexpr, scope, mb);
                if (!types_.record(mx.expr.type)
                    || !has_method(mx.expr.type, "size")
                    || !has_method(mx.expr.type, "data"))
                {
                    fail(
                        Error::Type,
                        "static_assert message must be a string literal or "
                        "provide size() and data()"
                    );
                }
                auto sz_x =
                    invoke_method(mb, mx, method_set(mx.expr.type, "size"), {});
                if (!types_.integral(sz_x.expr.type))
                {
                    fail(
                        Error::Type,
                        "static_assert message size() must return integral"
                    );
                }
                auto sz_reg = value_reg(mb, sz_x);
                auto data_x =
                    invoke_method(mb, mx, method_set(mx.expr.type, "data"), {});
                auto dt = types_.get(decay(types_, data_x.expr.type));
                if (dt.kind != TypeKind::Pointer
                    || types_.get(dt.element).kind != TypeKind::Builtin
                    || (types_.get(dt.element).builtin != Builtin::Char
                        && types_.get(dt.element).builtin != Builtin::Char8))
                {
                    fail(
                        Error::Type,
                        "static_assert message data() must return char pointer"
                    );
                }
                auto data_reg = value_reg(mb, data_x);
                mfull.finish();
                Builder sz_b = mb;
                cleanup(sz_b, 0);
                sz_b.object_scopes.pop_back();
                auto sz_ev = evaluate(std::move(sz_b), sz_reg);
                if (sz_ev.status != Status::Valid)
                {
                    fail(sz_ev.error, sz_ev.message.c_str());
                }
                auto* sz_iv = std::get_if<Integer>(&sz_ev.value);
                if (!sz_iv || sz_iv->negative())
                {
                    fail(Error::Type, "invalid static_assert message length");
                }
                auto len = std::min<std::uint64_t>(sz_iv->bits, 256);
                if (len)
                {
                    message += ": ";
                    for (std::uint64_t ci = 0; ci < len; ++ci)
                    {
                        Builder cb  = mb;
                        auto    ptr = cb.binary(
                            vm::Op::Offset,
                            data_reg,
                            cb.integer(Integer::make({64, false, false}, ci)),
                            1u
                        );
                        auto ch = cb.reg();
                        cb.emit({.op = vm::Op::Load, .dst = ch, .a = ptr});
                        cleanup(cb, 0);
                        cb.object_scopes.pop_back();
                        auto cev = evaluate(std::move(cb), ch);
                        if (cev.status != Status::Valid)
                        {
                            fail(cev.error, cev.message.c_str());
                        }
                        if (auto* ch_iv = std::get_if<Integer>(&cev.value))
                        {
                            unsigned char c =
                                static_cast<unsigned char>(ch_iv->bits);
                            if (c == 0)
                            {
                                message += "\\0";
                            }
                            else
                            {
                                message += char(c);
                            }
                        }
                    }
                }
                cleanup(mb, 0);
                mb.object_scopes.pop_back();
            }
        }
        auto v = constant_expression(tree, expr, scope, true);
        if (!v.truth())
        {
            fail_diag(
                Error::NonConstant,
                static_cast<std::uint32_t>(
                    diagnostics::ErrorCode::DeclarationStaticAssertionFailed
                ),
                message,
                to_diag_span(tree, n)
            );
        }
        publish(n, st::Field(st::Facet::Constraints), st::Value::boolean(true));
    }

    void Session::contract_assertion(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        if (tree.direct(n, "attribute-specifier-seq"))
        {
            fail(Error::Unsupported, "contract attributes not lowered");
        }
        ContractSemantic sem = opt_.contract_semantic;
        if (auto control = tree.direct(n, "assertion-control-specifier"))
        {
            auto id = tree.direct(control, "id-expression");
            if (!id)
            {
                fail(Error::Conflict, "contract control name missing");
            }
            auto sym     = unique_syntax(tree, id, scope);
            bool matched = false;
            for (auto [cname, csem] :
                 std::array<std::pair<char const*, ContractSemantic>, 3>{
                     {{"enforced", ContractSemantic::Enforce},
                      {"observed", ContractSemantic::Observe},
                      {"ignored", ContractSemantic::Ignore}}
                 })
            {
                std::array<std::string, 4> const standard{
                    "std",
                    "contracts",
                    "controls",
                    cname
                };
                auto canonical = qualified_lookup(
                    scope,
                    standard,
                    tree.get(id).span.range.end(),
                    true
                );
                if (canonical.status == Status::Valid
                    && canonical.symbols.size() == 1
                    && canonical.symbols.front() == sym)
                {
                    sem     = csem;
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                fail(
                    Error::Type,
                    "assertion control must denote "
                    "std::contracts::controls::enforced/observed/ignored"
                );
            }
            auto& decl = scopes_.get(sym);
            if (decl.kind != NameKind::Variable
                || !contains(types_.get(decl.type).cv, CV::Const)
                || dependent(types_, decl.type))
            {
                fail(
                    Error::Type,
                    "invalid standard contract control declaration"
                );
            }
            publish(
                control,
                ContractControlTarget,
                st::Value::node(decl.syntax)
            );
            publish(
                id,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
        }
        auto pred = tree.direct(n, "conditional-expression");
        if (!pred)
        {
            fail(Error::Conflict, "missing contract predicate");
        }
        if (!tree.collect(pred, "lambda-expression", 2).empty())
        {
            fail(Error::Unsupported, "contract lambda scope not lowered");
        }
        if (sem == ContractSemantic::Ignore)
        {
            // Type-check predicate in an isolated builder without emitting
            // runtime checks.
            Builder check_b = b;

            struct Guard
            {
                Builder& b;
                bool     old;

                ~Guard()
                {
                    b.contract_predicate = old;
                }
            } guard{check_b, check_b.contract_predicate};

            check_b.contract_predicate = true;
            FullExpression full(*this, check_b);
            auto           x = expression(tree, pred, scope, check_b);
            (void)converted(check_b, x, types_.builtin(Builtin::Bool), true);
            full.finish();
            return;
        }
        if (sem == ContractSemantic::Observe)
        {
            // Observe semantic: evaluate predicate safely (catching exceptions)
            // without terminating.
            auto caught = b.reg();
            auto begin  = b.emit({.op = vm::Op::BeginTry, .dst = caught});

            struct Guard
            {
                Builder& b;
                bool     old;

                ~Guard()
                {
                    b.contract_predicate = old;
                }
            } guard{b, b.contract_predicate};

            b.contract_predicate = true;
            FullExpression full(*this, b);
            auto           x = expression(tree, pred, scope, b);
            (void)converted(b, x, types_.builtin(Builtin::Bool), true);
            full.finish();
            b.emit({.op = vm::Op::EndTry});
            auto jump         = b.emit({.op = vm::Op::Jump});
            b.code[begin].aux = b.pc();
            b.code[jump].aux  = b.pc();
            return;
        }
        // Enforce / QuickEnforce: terminating checking policy. The temporary
        // handler turns an exception into an assertion violation rather than
        // allowing a surrounding source try/catch to recover from it.
        auto caught = b.reg();
        auto begin  = b.emit({.op = vm::Op::BeginTry, .dst = caught});

        struct Guard
        {
            Builder& b;
            bool     old;

            ~Guard()
            {
                b.contract_predicate = old;
            }
        } guard{b, b.contract_predicate};

        b.contract_predicate = true;
        FullExpression full(*this, b);
        auto           x = expression(tree, pred, scope, b);
        auto value       = converted(b, x, types_.builtin(Builtin::Bool), true);
        auto saved       = b.reg();
        b.move(saved, value);
        full.finish();
        b.emit({.op = vm::Op::EndTry});
        b.emit({.op = vm::Op::Assert, .a = saved});
        auto jump         = b.emit({.op = vm::Op::Jump});
        b.code[begin].aux = b.pc();
        auto no           = b.integer(Integer::truth(false));
        b.emit({.op = vm::Op::Assert, .a = no});
        b.code[jump].aux = b.pc();
    }

    void Session::function_return(FunctionContext& f, std::uint32_t value)
    {
        auto& b = f.builder;
        if (f.posts.empty())
        {
            cleanup(b, 0);
            if (value == vm::invalid)
            {
                b.emit({.op = vm::Op::ReturnVoid});
            }
            else
            {
                b.emit({.op = vm::Op::Return, .a = value});
            }
            return;
        }
        cleanup(b, 1);
        if (value != vm::invalid)
        {
            if (f.result_reg == vm::invalid)
            {
                fail(Error::Conflict, "postcondition result register missing");
            }
            b.move(f.result_reg, value);
        }
        f.post_edges.push_back(b.emit({.op = vm::Op::Jump}));
    }

    Session::EvalExpr Session::full_value_expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b,
        bool     contextual
    )
    {
        FullExpression full(*this, b);
        auto           x = expression(tree, n, scope, b);
        if (contextual && types_.record(x.expr.type))
        {
            x = {
                {types_.builtin(Builtin::Bool)},
                converted(b, x, types_.builtin(Builtin::Bool), true)
            };
        }
        if (b.temporaries.size() > full.mark)
        {
            auto value = value_reg(b, x);
            auto saved = b.reg();
            b.move(saved, value);
            x.reg            = saved;
            x.address        = vm::invalid;
            x.object         = vm::invalid;
            x.temporary_root = vm::invalid;
        }
        full.finish();
        return x;
    }

    Session::EvalExpr Session::condition_expression(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f,
        bool             contextual
    )
    {
        if (auto decl = tree.direct(n, "condition-declaration"))
        {
            auto sp   = tree.direct(decl, "decl-specifier-seq"),
                 dn   = tree.direct(decl, "declarator"),
                 init = tree.direct(decl, "brace-or-equal-initializer");
            if (!sp || !dn || !init
                || tree.direct(decl, "attribute-specifier-seq"))
            {
                fail(
                    Error::Unsupported,
                    "structured or attributed condition declaration"
                );
            }
            auto spec = specifiers(tree, sp, scope);
            auto base = spec.automatic
                            ? types_.nominal(TypeKind::Dependent, decl)
                            : spec.type;
            auto d    = declarator(tree, dn, base, scope);
            if (!d.name_token)
            {
                fail(Error::Type, "condition name missing");
            }
            auto name = tree.identifier(d.name_token);
            variable(tree, decl, d, spec, init, scope, &f.builder);
            auto found = scopes_.existing(scope, name);
            if (found.size() != 1)
            {
                fail(Error::Conflict, "condition binding");
            }
            auto sym  = found.front();
            auto type = scopes_.get(sym).type;
            if (!scalar(types_, decay(types_, type))
                || types_.get(type).kind == TypeKind::Array
                || types_.get(type).kind == TypeKind::Function)
            {
                fail(Error::Type, "invalid condition declaration type");
            }
            EvalExpr result{
                {types_.remove_reference(type), Category::LValue},
                vm::invalid,
                sym
            };
            if (auto i = f.builder.reference_locals.find(sym);
                i != f.builder.reference_locals.end())
            {
                result.address = i->second;
            }
            else
            {
                result.reg = f.builder.locals.at(sym);
            }
            publish_expr(n, result);
            return result;
        }
        return full_value_expression(tree, n, scope, f.builder, contextual);
    }

    void Session::switch_statement(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f
    )
    {
        auto&       b     = f.builder;
        auto        inner = scopes_.create(tree.get(n).span.file, scope);
        ObjectScope life(*this, b);
        init_statement(tree, tree.direct(n, "init-statement"), inner, f);
        auto cond = tree.direct(n, "condition"),
             st   = tree.direct(n, "statement");
        if (!cond || !st)
        {
            fail(Error::Conflict, "switch shape");
        }
        auto x       = condition_expression(tree, cond, inner, f, false);
        auto cond_ty = types_.unqualify(x.expr.type);
        bool is_enum = types_.get(cond_ty).kind == TypeKind::Enum;
        if (!types_.representation(cond_ty))
        {
            fail(
                Error::Unsupported,
                "switch requires integral or enum operand in this lowering"
            );
        }
        auto promoted =
            is_enum ? types_.get(cond_ty).element : types_.promote(cond_ty);
        auto fmt = types_.integral(promoted)->format;
        auto key = b.reg();
        b.move(
            key,
            is_enum ? value_reg(b, x) : arithmetic_cast(b, x, promoted)
        );
        auto dispatch_jump = b.emit({.op = vm::Op::Jump});
        auto body          = tree.direct(st, "compound-statement");
        if (!body)
        {
            fail(Error::Unsupported, "switch body must be compound");
        }
        auto        child = scopes_.create(tree.get(body).span.file, inner);
        ObjectScope bodylife(*this, b);
        push_loop(f, {vm::invalid, {}, {}, b.object_scopes.size(), true});
        std::map<std::uint64_t, std::uint32_t> cases;
        std::optional<std::uint32_t>           otherwise;
        auto                                   register_label = [&](NodeId lab)
        {
            if (!lab || tree.direct(lab, "attribute-specifier-seq"))
            {
                fail(Error::Unsupported, "attributed or malformed case label");
            }
            auto tokens = tree.kids(lab);
            if (tokens.empty())
            {
                fail(Error::Conflict, "empty case label");
            }
            auto keyword = tree.spelling(tokens.front());
            if (keyword == "case")
            {
                auto c = tree.direct(lab, "constant-expression");
                if (!c)
                {
                    fail(Error::Conflict, "case value");
                }
                Integer v{};
                if (is_enum)
                {
                    Builder cb(opt_.lowering);
                    cb.immediate_context = true;
                    FullExpression cfull(*this, cb);
                    auto           cx = expression(tree, c, child, cb);
                    if (types_.unqualify(cx.expr.type) != cond_ty)
                    {
                        fail(Error::Type, "case label enum type mismatch");
                    }
                    auto creg = value_reg(cb, cx);
                    cfull.finish();
                    auto cr = evaluate(std::move(cb), creg);
                    if (cr.status != Status::Valid)
                    {
                        fail(cr.error, cr.message.c_str());
                    }
                    auto* cv = std::get_if<Integer>(&cr.value);
                    if (!cv)
                    {
                        fail(
                            Error::Unsupported,
                            "case enum constant is not integral"
                        );
                    }
                    v = *cv;
                }
                else
                {
                    v = constant_expression(tree, c, child);
                }
                auto w = v.cast(fmt);
                if (v.negative() != w.negative()
                    || v.magnitude() != w.magnitude())
                {
                    fail(Error::Conversion, "case value out of range");
                }
                if (!cases.emplace(w.bits, b.pc()).second)
                {
                    fail(Error::Type, "duplicate case label");
                }
            }
            else if (keyword == "default")
            {
                if (otherwise)
                {
                    fail(Error::Type, "duplicate default label");
                }
                otherwise = b.pc();
            }
            else
            {
                fail(Error::Unsupported, "goto label in switch");
            }
        };
        auto seq = tree.direct(body, "statement-seq");
        if (seq)
        {
            for (auto entry :
                 tree.collect(seq, "statement", opt_.max_region_nodes))
            {
                auto q = entry;
                for (;;)
                {
                    auto label = tree.direct(q, "labeled-statement");
                    if (!label)
                    {
                        break;
                    }
                    auto lab  = tree.direct(label, "label"),
                         stmt = tree.direct(label, "statement");
                    if (!stmt)
                    {
                        fail(Error::Conflict, "missing labeled statement");
                    }
                    register_label(lab);
                    q = stmt;
                }
                if (tree.direct(q, "declaration-statement"))
                {
                    fail(
                        Error::Unsupported,
                        "switch declaration crossing labels requires lifetime "
                        "CFG"
                    );
                }
                statement(tree, q, child, f);
            }
        }
        if (auto trailing = tree.direct(body, "label-seq"))
        {
            for (auto label :
                 tree.collect(trailing, "label", opt_.max_region_nodes))
            {
                register_label(label);
            }
        }
        bodylife.close();
        scopes_.close(child);
        auto finish               = b.emit({.op = vm::Op::Jump});
        auto dispatch             = b.pc();
        b.code[dispatch_jump].aux = dispatch;
        for (auto [v, target] : cases)
        {
            auto test =
                b.binary(vm::Op::Eq, key, b.integer(Integer::make(fmt, v)));
            auto branch =
                b.emit({.op = vm::Op::Branch, .a = test, .b = target});
            b.code[branch].aux = b.pc();
        }
        auto fallback        = b.emit({.op = vm::Op::Jump});
        auto end             = b.pc();
        b.code[fallback].aux = otherwise.value_or(end);
        b.code[finish].aux   = end;
        for (auto at : f.loops.back().breaks)
        {
            b.code[at].aux = end;
        }
        f.loops.pop_back();
        life.close();
        scopes_.close(inner);
    }

    void Session::try_statement(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f
    )
    {
        auto& b        = f.builder;
        auto  body     = tree.direct(n, "compound-statement"),
              handlers = tree.direct(n, "handler-seq");
        if (!body || !handlers)
        {
            fail(Error::Conflict, "try statement shape");
        }
        auto hs = tree.collect(handlers, "handler", opt_.max_region_nodes);
        if (hs.empty())
        {
            fail(Error::Conflict, "empty handler-seq");
        }
        auto saved = b.reg();
        auto begin = b.emit({.op = vm::Op::BeginTry, .dst = saved});
        {
            ObjectScope boundary(*this, b);
            b.try_scopes.insert(b.object_scopes.size());
            statement(tree, body, scope, f);
            boundary.close();
        }
        auto jump         = b.emit({.op = vm::Op::Jump});
        b.code[begin].aux = b.pc();
        std::vector<std::uint32_t> done_jumps{jump};
        bool                       seen_ellipsis = false;
        for (std::size_t hi = 0; hi < hs.size(); ++hi)
        {
            if (seen_ellipsis)
            {
                fail(Error::Type, "catch(...) must be the last handler");
            }
            auto h        = hs[hi];
            auto decl     = tree.direct(h, "exception-declaration"),
                 compound = tree.direct(h, "compound-statement");
            if (!decl || !compound
                || tree.direct(decl, "attribute-specifier-seq"))
            {
                fail(Error::Unsupported, "exception declaration shape");
            }
            auto        inner = scopes_.create(tree.get(h).span.file, scope);
            ObjectScope life(*this, b);
            Builder::Caught caught{saved};
            auto            tokens = tree.tokens(decl, 256);
            if (tokens.size() == 1
                && tree.get(tokens.front()).token == Token::Ellipsis)
            {
                seen_ellipsis = true;
            }
            else
            {
                auto sp       = tree.direct(decl, "type-specifier-seq"),
                     dn       = tree.direct(decl, "declarator");
                auto abstract = tree.direct(decl, "abstract-declarator");
                if (!sp)
                {
                    fail(Error::Unsupported, "exception declaration type");
                }
                if (!dn)
                {
                    dn = abstract;
                }
                auto spec = specifiers(tree, sp, inner);
                if (spec.automatic || spec.constant || spec.immediate
                    || spec.constinit_ || spec.typedef_ || spec.external
                    || spec.static_)
                {
                    fail(Error::Type, "invalid catch specifier");
                }
                auto d    = dn ? declarator(tree, dn, spec.type, inner)
                               : Decl{{}, spec.type, {}};
                auto base = types_.remove_reference(d.type);
                {
                    auto check_t = base;
                    if (types_.get(check_t).kind == TypeKind::Pointer)
                    {
                        check_t = types_.get(check_t).element;
                    }
                    if (types_.is_void(check_t)
                        && (types_.get(base).kind != TypeKind::Pointer))
                    {
                        fail(Error::Type, "cannot catch void");
                    }
                    if ((types_.get(check_t).kind == TypeKind::Record
                         && !types_.record(check_t))
                        || (types_.get(check_t).kind == TypeKind::Array
                            && !types_.get(check_t).extent))
                    {
                        fail(Error::Type, "cannot catch incomplete type");
                    }
                }
                if (contains(types_.get(base).cv, CV::Volatile)
                    || types_.get(d.type).kind == TypeKind::RReference)
                {
                    fail(
                        Error::Unsupported,
                        "unsupported catch handler qualifier"
                    );
                }
                if (d.name_token)
                {
                    auto t  = d.name_token;
                    auto id = scopes_.declare(
                        inner,
                        {tree.identifier(t),
                         NameKind::Variable,
                         d.type,
                         decl,
                         tree.get(t).span.file,
                         tree.get(t).span.range.end()}
                    );
                    if (types_.record(base))
                    {
                        if (types_.reference(d.type))
                        {
                            b.record_locals.emplace(
                                id,
                                project_object(b, base, saved)
                            );
                        }
                        else
                        {
                            auto dst = allocate_object(b, base);
                            copy_initialize_aggregate(
                                b,
                                dst,
                                project_object(b, base, saved)
                            );
                            b.record_locals.emplace(id, dst);
                            b.object_scopes.back().emplace_back(dst, true);
                        }
                    }
                    else if (
                        types_.arithmetic(base)
                        || types_.get(base).kind == TypeKind::Pointer
                        || types_.get(base).kind == TypeKind::Enum
                    )
                    {
                        auto local   = allocate_object(b, base);
                        auto address = b.objects.at(local).address;
                        b.emit({.op = vm::Op::Store, .a = address, .b = saved});
                        b.reference_locals.emplace(id, address);
                        b.object_scopes.back().emplace_back(address);
                        if (types_.reference(d.type))
                        {
                            caught.address = address;
                        }
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "unsupported catch handler type"
                        );
                    }
                    publish_type(decl, d.type);
                    publish_type(t, d.type);
                    publish(
                        t,
                        st::Field(st::Facet::Binding),
                        st::Value::node(decl)
                    );
                }
            }
            b.caught.push_back(caught);
            if (auto seq = tree.direct(compound, "statement-seq"))
            {
                for (auto item : tree.collect(seq, "statement"))
                {
                    statement(tree, item, inner, f);
                }
            }
            if (tree.direct(compound, "label-seq"))
            {
                fail(Error::Unsupported, "labels require CFG analysis");
            }
            b.caught.pop_back();
            life.close();
            scopes_.close(inner);
            if (hi + 1 < hs.size())
            {
                done_jumps.push_back(b.emit({.op = vm::Op::Jump}));
            }
        }
        for (auto j : done_jumps)
        {
            b.code[j].aux = b.pc();
        }
    }

    void Session::range_for_statement(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f
    )
    {
        auto decl = tree.direct(n, "for-range-declaration"),
             init = tree.direct(n, "for-range-initializer"),
             body = tree.direct(n, "statement");
        if (!decl || !init || !body)
        {
            fail(Error::Conflict, "range-for shape");
        }
        auto&       b     = f.builder;
        auto        inner = scopes_.create(tree.get(n).span.file, scope);
        ObjectScope life(*this, b);
        init_statement(tree, tree.direct(n, "init-statement"), inner, f);
        auto range = expression(
            tree,
            tree.direct(init, "expr-or-braced-init-list"),
            inner,
            b
        );
        auto a       = types_.get(range.expr.type);
        auto sb_decl = tree.direct(decl, "structured-binding-declaration");
        auto sp = sb_decl ? NodeId{} : tree.direct(decl, "decl-specifier-seq"),
             dn = sb_decl ? NodeId{} : tree.direct(decl, "declarator");
        if (!sb_decl
            && (!sp || !dn || tree.direct(decl, "attribute-specifier-seq")))
        {
            fail(Error::Unsupported, "attributed range declaration");
        }

        auto bind_range_var = [&](ScopeId variable_scope, EvalExpr element)
        {
            if (sb_decl)
            {
                auto sb_sp   = tree.direct(sb_decl, "decl-specifier-seq"),
                     sb_list = tree.direct(sb_decl, "sb-identifier-list"),
                     sb_ref  = tree.direct(sb_decl, "ref-qualifier");
                if (!sb_sp || !sb_list)
                {
                    fail(Error::Conflict, "range structured binding shape");
                }
                auto  sb_spec = specifiers(tree, sb_sp, variable_scope);
                bool  alias   = bool(sb_ref);
                auto* r       = types_.record(element.expr.type);
                if (!r || r->is_union || !r->bases.empty())
                {
                    fail(
                        Error::Unsupported,
                        "range structured binding requires aggregate record"
                    );
                }
                auto names = tree.collect(
                    sb_list,
                    "sb-identifier",
                    opt_.max_region_nodes
                );
                if (names.size() != r->members.size())
                {
                    fail(
                        Error::Type,
                        "range structured binding count mismatch"
                    );
                }
                auto hidden = types_.qualify(
                    alias ? element.expr.type
                          : types_.unqualify(element.expr.type),
                    sb_spec.cv
                );
                auto obj = element.object;
                if (!alias)
                {
                    obj = allocate_object(b, hidden);
                    copy_initialize_aggregate(b, obj, element.object);
                    b.object_scopes.back().emplace_back(obj, true);
                }
                for (std::size_t i = 0; i < names.size(); ++i)
                {
                    auto ts  = tree.tokens(names[i], 3);
                    auto tok = ts.back();
                    auto mty = types_.qualify(
                        r->members[i].type,
                        types_.get(hidden).cv
                    );
                    auto cid = b.objects.at(obj).children.at(i);
                    auto sym = scopes_.declare(
                        variable_scope,
                        {tree.identifier(tok),
                         NameKind::Variable,
                         mty,
                         annotation_node(names[i]),
                         tree.get(tok).span.file,
                         tree.get(decl).span.range.end()}
                    );
                    if (types_.record(mty))
                    {
                        b.record_locals.emplace(sym, cid);
                    }
                    else
                    {
                        b.reference_locals.emplace(
                            sym,
                            b.objects.at(cid).address
                        );
                    }
                    publish_type(names[i], mty);
                    publish_type(tok, mty);
                    publish(
                        tok,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(names[i]))
                    );
                }
                return;
            }
            auto spec = specifiers(tree, sp, inner);
            if (spec.constant || spec.immediate || spec.constinit_
                || spec.external || spec.static_ || spec.typedef_)
            {
                fail(Error::Unsupported, "range variable specifier");
            }
            auto placeholder = spec.automatic
                                   ? types_.nominal(TypeKind::Dependent, decl)
                                   : spec.type;
            auto d           = declarator(tree, dn, placeholder, inner);
            auto type        = d.type;
            auto elem_ty     = element.expr.type;
            if (spec.automatic)
            {
                auto k = types_.get(type).kind;
                if (k == TypeKind::Dependent)
                {
                    type = types_.qualify(types_.unqualify(elem_ty), spec.cv);
                }
                else if (
                    (k == TypeKind::LReference || k == TypeKind::RReference)
                    && types_.get(type).element == placeholder
                )
                {
                    if (k == TypeKind::RReference && spec.cv != CV::None)
                    {
                        fail(
                            Error::Type,
                            "cv-qualified auto rvalue reference cannot bind "
                            "lvalue range element"
                        );
                    }
                    type = types_.ref(types_.qualify(elem_ty, spec.cv), true);
                }
                else
                {
                    fail(Error::Unsupported, "range auto declarator");
                }
            }
            if (!d.name_token)
            {
                fail(Error::Unsupported, "unnamed range variable");
            }
            auto name = tree.identifier(d.name_token);
            check_template_shadow(name);
            auto id = scopes_.declare(
                variable_scope,
                {name,
                 NameKind::Variable,
                 type,
                 annotation_node(decl),
                 tree.get(decl).span.file,
                 tree.get(decl).span.range.end()}
            );
            publish_type(decl, type);
            publish_type(d.name_token, type);
            publish(
                d.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(decl))
            );
            if (types_.reference(type))
            {
                auto base = types_.remove_reference(type);
                auto addr = bound_argument(b, element, type);
                if (types_.record(base))
                {
                    b.record_locals.emplace(id, project_object(b, base, addr));
                }
                else
                {
                    b.reference_locals.emplace(id, addr);
                }
            }
            else if (types_.record(type))
            {
                auto dest = allocate_object(b, type);
                copy_initialize_aggregate(b, dest, element.object);
                b.record_locals.emplace(id, dest);
                b.object_scopes.back().emplace_back(dest, true);
            }
            else
            {
                auto value  = converted(b, element, type);
                auto object = allocate_object(b, type);
                auto local  = b.objects.at(object).address;
                b.emit({.op = vm::Op::Store, .a = local, .b = value});
                b.reference_locals.emplace(id, local);
                b.object_scopes.back().emplace_back(local);
            }
        };

        if (a.kind == TypeKind::Record && has_method(range.expr.type, "begin")
            && has_method(range.expr.type, "end"))
        {
            auto beg_ev = invoke_method(
                b,
                range,
                method_set(range.expr.type, "begin"),
                {}
            );
            auto end_ev =
                invoke_method(b, range, method_set(range.expr.type, "end"), {});
            auto  it_ty   = decay(types_, beg_ev.expr.type);
            auto& it_info = types_.get(it_ty);
            if (it_info.kind != TypeKind::Pointer)
            {
                fail(
                    Error::Unsupported,
                    "range-for iterator must be pointer in this lowering"
                );
            }
            auto it_reg = b.reg();
            b.move(it_reg, value_reg(b, beg_ev));
            auto last_reg = b.reg();
            b.move(last_reg, value_reg(b, end_ev));
            auto one         = b.integer(Integer::make({64, false, false}, 1));
            auto start       = b.pc();
            auto more        = b.binary(vm::Op::Ne, it_reg, last_reg);
            auto branch      = b.emit({.op = vm::Op::Branch, .a = more});
            b.code[branch].b = b.pc();
            auto depth       = b.object_scopes.size();
            auto variable_scope =
                scopes_.create(tree.get(decl).span.file, inner);
            ObjectScope iteration(*this, b);
            auto        elem_ty = it_info.element;
            EvalExpr    element = types_.record(elem_ty)
                                      ? object_expr(
                                            b,
                                            project_object(b, elem_ty, it_reg),
                                            elem_ty,
                                            Category::LValue
                                        )
                                      : EvalExpr{
                                            {elem_ty, Category::LValue},
                                            vm::invalid,
                                            {},
                                            it_reg
                                        };
            bind_range_var(variable_scope, element);
            push_loop(f, {vm::invalid, {}, {}, depth});
            scoped_statement(tree, body, variable_scope, f);
            iteration.close();
            scopes_.close(variable_scope);
            auto next = b.pc();
            for (auto at : f.loops.back().continues)
            {
                b.code[at].aux = next;
            }
            b.move(
                it_reg,
                b.binary(
                    vm::Op::Offset,
                    it_reg,
                    one,
                    element_stride(it_info.element)
                )
            );
            b.emit({.op = vm::Op::Jump, .aux = start});
            auto end_pc        = b.pc();
            b.code[branch].aux = end_pc;
            for (auto at : f.loops.back().breaks)
            {
                b.code[at].aux = end_pc;
            }
            f.loops.pop_back();
            life.close();
            scopes_.close(inner);
            return;
        }
        if (a.kind != TypeKind::Array || !a.extent
            || range.expr.category != Category::LValue
            || range.temporary_root != vm::invalid
            || contains(types_.get(a.element).cv, CV::Volatile))
        {
            fail(
                Error::Unsupported,
                "range-for requires addressable array or begin()/end() range"
            );
        }
        auto ptr = b.reg();
        b.move(ptr, value_reg(b, range));
        auto variable_scope = scopes_.create(tree.get(decl).span.file, inner);
        auto index          = b.integer(Integer::make({64, false, false}, 0)),
             limit  = b.integer(Integer::make({64, false, false}, a.extent)),
             one    = b.integer(Integer::make({64, false, false}, 1));
        auto start  = b.pc();
        auto more   = b.binary(vm::Op::Lt, index, limit);
        auto branch = b.emit({.op = vm::Op::Branch, .a = more});
        b.code[branch].b  = b.pc();
        auto        depth = b.object_scopes.size();
        ObjectScope iteration(*this, b);
        auto        address =
            b.binary(vm::Op::Offset, ptr, index, element_stride(a.element));
        EvalExpr element = types_.record(a.element)
                               ? object_expr(
                                     b,
                                     project_object(b, a.element, address),
                                     a.element,
                                     Category::LValue
                                 )
                               : EvalExpr{
                                     {a.element, Category::LValue},
                                     vm::invalid,
                                     {},
                                     address
                                 };
        bind_range_var(variable_scope, element);
        push_loop(f, {vm::invalid, {}, {}, depth});
        scoped_statement(tree, body, variable_scope, f);
        iteration.close();
        scopes_.close(variable_scope);
        auto next = b.pc();
        for (auto at : f.loops.back().continues)
        {
            b.code[at].aux = next;
        }
        b.move(index, b.binary(vm::Op::Add, index, one));
        b.emit({.op = vm::Op::Jump, .aux = start});
        auto end           = b.pc();
        b.code[branch].aux = end;
        for (auto at : f.loops.back().breaks)
        {
            b.code[at].aux = end;
        }
        f.loops.pop_back();
        life.close();
        scopes_.close(inner);
    }

    void Session::expansion_statement(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f
    )
    {
        auto decl = tree.direct(n, "for-range-declaration"),
             init = tree.direct(n, "expansion-initializer"),
             body = tree.direct(n, "compound-statement");
        if (!decl || !init || !body)
        {
            fail(Error::Conflict, "expansion statement shape");
        }
        auto sp = tree.direct(decl, "decl-specifier-seq"),
             dn = tree.direct(decl, "declarator");
        if (!sp || !dn || tree.direct(decl, "attribute-specifier-seq"))
        {
            fail(Error::Unsupported, "expansion variable declarator");
        }
        auto&       b     = f.builder;
        auto        inner = scopes_.create(tree.get(n).span.file, scope);
        ObjectScope life(*this, b);
        init_statement(tree, tree.direct(n, "init-statement"), inner, f);
        auto spec = specifiers(tree, sp, inner);
        if (spec.immediate || spec.constinit_ || spec.external || spec.static_
            || spec.typedef_ || contains(spec.cv, CV::Volatile))
        {
            fail(Error::Type, "invalid expansion variable specifier");
        }
        auto list = tree.direct(init, "expansion-init-list");
        if (!list)
        {
            auto expr_node = tree.direct(init, "expression");
            if (!expr_node)
            {
                fail(
                    Error::Unsupported,
                    "expansion initializer requires init-list or meta sequence "
                    "expression"
                );
            }
            std::vector<Reflection> seq =
                evaluate_meta_sequence(tree, expr_node, inner, &b);
            if (seq.size() > opt_.max_template_steps || seq.size() >= 0x100000u)
            {
                fail(Error::Budget, "expansion iteration budget");
            }
            publish(n, ExpansionCount, st::Value::u64(seq.size()));
            push_loop(f, {vm::invalid, {}, {}, b.object_scopes.size()});
            for (std::size_t i = 0; i < seq.size(); ++i)
            {
                Depth       guard(*this);
                auto        iter = scopes_.create(tree.get(n).span.file, inner);
                ObjectScope lifetime(*this, b);
                auto root = graph_->create_annotation();
                raw_publish(root, InstanceOrigin, st::Value::node(n));
                publish(
                    n,
                    ExpansionIteration(std::uint32_t(i)),
                    st::Value::node(root)
                );
                AnnotationContext context{root, tree.get(n).span};
                if (annotation_)
                {
                    context.parameter_names = annotation_->parameter_names;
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

                annotation_ = &context;
                auto base   = spec.automatic
                                  ? types_.qualify(types_.meta_info(), spec.cv)
                                  : spec.type;
                auto d      = declarator(tree, dn, base, iter);
                auto type   = d.type;
                if (!d.name_token
                    || types_.get(types_.unqualify(type)).kind
                           != TypeKind::MetaInfo)
                {
                    fail(
                        Error::Type,
                        "meta sequence expansion variable must have "
                        "std::meta::info type"
                    );
                }
                if (spec.constant)
                {
                    type = types_.qualify(type, CV::Const);
                }
                auto name = tree.identifier(d.name_token);
                check_template_shadow(name);
                auto id = scopes_.declare(
                    iter,
                    {name,
                     NameKind::Variable,
                     type,
                     annotation_node(decl),
                     tree.get(decl).span.file,
                     tree.get(decl).span.range.end()}
                );
                publish_type(decl, type);
                publish_type(d.name_token, type);
                publish(
                    d.name_token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(annotation_node(decl))
                );
                reflection_constants_.emplace(id, seq[i]);
                publish_reflection(decl, seq[i]);
                statement(tree, body, iter, f);
                lifetime.close();
                scopes_.close(iter);
                auto next = b.pc();
                for (auto at : f.loops.back().continues)
                {
                    b.code[at].aux = next;
                }
                f.loops.back().continues.clear();
            }
            auto end = b.pc();
            for (auto at : f.loops.back().breaks)
            {
                b.code[at].aux = end;
            }
            f.loops.pop_back();
            life.close();
            scopes_.close(inner);
            return;
        }
        auto expressions = tree.direct(list, "expression-list");
        auto items       = argument_items(
            tree,
            expressions ? tree.direct(expressions, "initializer-list")
                        : NodeId{},
            "initializer-list",
            "initializer-clause"
        );
        struct ExpansionItem
        {
            NodeId syntax;
            std::optional<SymbolId> pack;
            std::size_t index;
        };
        std::vector<ExpansionItem> expanded;
        auto limit = std::min<std::size_t>(opt_.max_template_steps, 0xfffffu);
        for (auto [item, expand] : items)
        {
            std::optional<SymbolId> pack;
            if (expand)
            {
                pack = direct_pack_symbol(tree, item, inner);
                if (!pack || spec.constant)
                    fail(Error::Unsupported, "expansion requires a direct value pack");
            }
            auto count = pack ? pack_size(*pack) : 1u;
            if (count > limit - expanded.size())
                fail(Error::Budget, "expansion iteration budget");
            for (std::size_t index = 0; index < count; ++index)
                expanded.push_back({item, pack, index});
        }
        publish(n, ExpansionCount, st::Value::u64(expanded.size()));
        // Publish deduced types on each instance, never on shared syntax.
        push_loop(f, {vm::invalid, {}, {}, b.object_scopes.size()});
        for (std::size_t i = 0; i < expanded.size(); ++i)
        {
            Depth guard(*this);
            auto [item, pack, index] = expanded[i];
            auto           iter = scopes_.create(tree.get(n).span.file, inner);
            ObjectScope    lifetime(*this, b);
            FullExpression full(*this, b);
            auto           value = clause_init(tree, item);
            if (!value.expression || value.list)
            {
                fail(Error::Unsupported, "nested expansion initializer list");
            }
            EvalExpr                           x;
            std::optional<templates::Argument> constant;
            std::optional<Reflection>          meta_constant;
            if (spec.constant)
            {
                Builder probe(opt_.lowering);
                probe.immediate_context = true;
                auto px = expression(tree, value.expression, inner, probe);
                if (types_.get(px.expr.type).kind == TypeKind::MetaInfo)
                {
                    meta_constant =
                        evaluate_reflection(tree, value.expression, inner);
                    x            = {{types_.meta_info()}};
                    x.reflection = meta_constant;
                }
                else
                {
                    constant = value_argument(tree, value.expression, inner);
                    if (constant->kind != templates::ArgKind::Value)
                    {
                        fail(Error::Unsupported, "non-integral field constant");
                    }
                    x = {{constant->type}, b.integer(constant->value)};
                }
            }
            else
            {
                x = pack ? pack_element(*pack, index, b)
                         : expression(tree, value.expression, inner, b);
            }
            bool is_meta = types_.get(x.expr.type).kind == TypeKind::MetaInfo;
            if ((!is_meta && !types_.arithmetic(x.expr.type))
                || b.temporaries.size() != full.mark)
            {
                fail(
                    Error::Unsupported,
                    "expansion elements must be scalar or reflection without "
                    "temporary objects"
                );
            }
            auto root = graph_->create_annotation();
            raw_publish(root, InstanceOrigin, st::Value::node(n));
            publish(
                n,
                ExpansionIteration(std::uint32_t(i)),
                st::Value::node(root)
            );
            AnnotationContext context{root, tree.get(n).span};
            if (annotation_)
            {
                context.parameter_names = annotation_->parameter_names;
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

            annotation_ = &context;
            auto base =
                spec.automatic
                    ? types_.qualify(types_.unqualify(x.expr.type), spec.cv)
                    : spec.type;
            auto d    = declarator(tree, dn, base, iter);
            auto type = d.type;
            if (!d.name_token || (!is_meta && !types_.arithmetic(type))
                || types_.reference(type))
            {
                fail(
                    Error::Unsupported,
                    "expansion variable must be a by-value arithmetic or "
                    "reflection type"
                );
            }
            if (spec.constant)
            {
                type = types_.qualify(type, CV::Const);
            }
            auto name = tree.identifier(d.name_token);
            check_template_shadow(name);
            auto id = scopes_.declare(
                iter,
                {name,
                 NameKind::Variable,
                 type,
                 annotation_node(decl),
                 tree.get(decl).span.file,
                 tree.get(decl).span.range.end()}
            );
            publish_type(decl, type);
            publish_type(d.name_token, type);
            publish(
                d.name_token,
                st::Field(st::Facet::Binding),
                st::Value::node(annotation_node(decl))
            );
            if (meta_constant)
            {
                reflection_constants_.emplace(id, *meta_constant);
                publish_reflection(decl, *meta_constant);
            }
            else if (is_meta)
            {
                auto r =
                    x.reflection
                        ? *x.reflection
                        : evaluate_reflection(tree, value.expression, inner);
                reflection_constants_.emplace(id, r);
                publish_reflection(decl, r);
            }
            else if (constant)
            {
                auto fmt = types_.integral(type);
                if (!fmt)
                {
                    fail(
                        Error::Unsupported,
                        "constexpr expansion variable requires integral type"
                    );
                }
                auto v = constant->value.cast(fmt->format);
                scopes_.set_constant(id, v);
                publish_integer(decl, v);
            }
            else
            {
                auto reg     = converted(b, x, type);
                auto object  = allocate_object(b, type);
                auto address = b.objects.at(object).address;
                b.emit({.op = vm::Op::Store, .a = address, .b = reg});
                b.reference_locals.emplace(id, address);
                b.object_scopes.back().emplace_back(address);
            }
            full.finish();
            statement(tree, body, iter, f);
            lifetime.close();
            scopes_.close(iter);
            auto next = b.pc();
            for (auto at : f.loops.back().continues)
            {
                b.code[at].aux = next;
            }
            f.loops.back().continues.clear();
        }
        auto end = b.pc();
        for (auto at : f.loops.back().breaks)
        {
            b.code[at].aux = end;
        }
        f.loops.pop_back();
        life.close();
        scopes_.close(inner);
    }

    void Session::statement(
        Tree&            tree,
        NodeId           n,
        ScopeId          scope,
        FunctionContext& f
    )
    {
        Depth d(*this);
        n = tree.unwrap_optional(n);
        if (!n)
        {
            return;
        }
        auto  s = tree.get(n).symbol;
        auto  k = tree.kids(n);
        auto& b = f.builder;
        if (s == "statement")
        {
            auto attr = tree.direct(n, "attribute-specifier-seq");
            if (attr)
            {
                attributes(tree, attr, AttrPosition::Statement, scope);
                std::vector<NodeId> rest;
                for (auto c : k)
                {
                    if (tree.unwrap_optional(c) != attr)
                    {
                        rest.push_back(c);
                    }
                }
                k = std::move(rest);
            }
            if (k.size() != 1)
            {
                fail(Error::Unsupported, "statement attributes/labels");
            }
            statement(tree, k[0], scope, f);
            return;
        }
        if (s == "labeled-statement")
        {
            if (!f.pending_loop_labels.empty())
            {
                fail(Error::Conflict, "unconsumed loop labels");
            }
            auto                   labeled = n;
            NodeId                 target{};
            std::vector<LoopLabel> labels;
            for (std::size_t fuel = opt_.depth; fuel; --fuel)
            {
                auto lab  = tree.direct(labeled, "label"),
                     next = tree.direct(labeled, "statement");
                if (!lab || !next
                    || tree.direct(lab, "attribute-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "attributed or malformed named label"
                    );
                }
                auto parts = tree.kids(lab);
                if (parts.size() != 2
                    || tree.get(parts[0]).token != Token::Identifier
                    || tree.get(parts[1]).token != Token::Colon)
                {
                    fail(
                        Error::Unsupported,
                        "only identifier labels are supported"
                    );
                }
                auto lname = tree.identifier(parts[0]);
                if (f.goto_labels.contains(lname))
                {
                    bool shadows_loop = graph_->profile().version == ast::LanguageVersion::Cpp29Draft
                        && tree.direct(next, "iteration-statement")
                        && std::ranges::any_of(f.loops, [&](Loop const& loop) {
                            return std::ranges::any_of(loop.labels, [&](LoopLabel const& label) {
                                return label.name == lname;
                            });
                        });
                    if (!shadows_loop)
                        fail(Error::Type, "duplicate label in function");
                }
                else
                {
                    f.goto_labels.emplace(
                        lname,
                        std::pair{b.pc(), b.object_scopes.size()}
                    );
                }
                for (auto& pg : f.pending_gotos)
                {
                    if (pg.target == lname)
                    {
                        b.code[pg.jump_pc].aux = b.pc();
                    }
                }
                labels.push_back({lname, annotation_node(lab)});
                if (auto nested = tree.direct(next, "labeled-statement"))
                {
                    labeled = nested;
                    continue;
                }
                target = next;
                break;
            }
            if (!target)
            {
                fail(Error::Budget, "nested label depth");
            }
            auto selection = tree.direct(target, "selection-statement");
            bool is_loop_or_switch =
                tree.direct(target, "iteration-statement")
                || tree.direct(target, "expansion-statement")
                || (selection
                    && tree.spelling(tree.kids(selection).front()) == "switch");
            if (is_loop_or_switch
                && graph_->profile().version
                       == ast::LanguageVersion::Cpp29Draft)
            {
                f.pending_loop_labels = std::move(labels);
                statement(tree, target, scope, f);
                if (!f.pending_loop_labels.empty())
                {
                    fail(Error::Conflict, "loop did not consume labels");
                }
            }
            else
            {
                statement(tree, target, scope, f);
            }
            return;
        }
        if (s == "compound-statement")
        {
            auto        inner = scopes_.create(tree.get(n).span.file, scope);
            ObjectScope life(*this, b);
            if (auto seq = tree.direct(n, "statement-seq"))
            {
                for (auto item : tree.collect(seq, "statement"))
                {
                    DiagFrameGuard stmt_diag(
                        *this,
                        to_diag_span(tree, item),
                        "in statement"
                    );
                    statement(tree, item, inner, f);
                }
            }
            if (tree.direct(n, "label-seq"))
            {
                fail(Error::Unsupported, "labels require CFG analysis");
            }
            life.close();
            scopes_.close(inner);
            return;
        }
        if (s == "assertion-statement")
        {
            contract_assertion(tree, n, scope, b);
            return;
        }
        if (s == "coroutine-return-statement")
        {
            if (!active_coroutine_)
            {
                fail(Error::Type, "co_return outside coroutine");
            }
            auto& coro = *active_coroutine_;
            auto  e    = tree.direct(n, "expr-or-braced-init-list");
            auto  mit =
                record_methods_.find(types_.get(coro.promise_type).entity);
            if (!e)
            {
                if (!coro.has_return_void)
                {
                    fail(
                        Error::Type,
                        "co_return without expression requires "
                        "promise_type::return_void()"
                    );
                }
            }
            else
            {
                FullExpression full(*this, b);
                auto           x = sequenced_root_expression(tree, e, scope, b);
                if (types_.is_void(x.expr.type))
                {
                    if (!coro.has_return_void)
                    {
                        fail(
                            Error::Type,
                            "co_return of void expression requires "
                            "promise_type::return_void()"
                        );
                    }
                }
                else
                {
                    if (!coro.has_return_value)
                    {
                        fail(
                            Error::Type,
                            "co_return with value requires "
                            "promise_type::return_value(...)"
                        );
                    }
                    Method const* rv = nullptr;
                    if (mit != record_methods_.end())
                    {
                        for (auto& m : mit->second)
                        {
                            if (m.name == "return_value")
                            {
                                rv = &m;
                                break;
                            }
                        }
                    }
                    if (!rv
                        || types_.get(rv->declaration.type).parameters.size()
                               != 1)
                    {
                        fail(
                            Error::Type,
                            "invalid promise_type::return_value signature"
                        );
                    }
                    (void)converted(
                        b,
                        x,
                        types_.get(rv->declaration.type).parameters.front()
                    );
                }
                full.finish();
            }
            cleanup(b, 1);
            active_coro_return_edges_.push_back(b.emit({.op = vm::Op::Jump}));
            return;
        }
        if (s == "expansion-statement")
        {
            expansion_statement(tree, n, scope, f);
            return;
        }
        if (s == "declaration-statement")
        {
            analyze_declaration(tree, n, scope, &b);
            return;
        }
        if (s == "try-block")
        {
            try_statement(tree, n, scope, f);
            return;
        }
        if (s == "expression-statement")
        {
            if (auto e = tree.direct(n, "expression"))
            {
                FullExpression full(*this, b);
                auto           target = e;
                for (std::size_t i = 0; i < opt_.depth; ++i)
                {
                    auto k = tree.kids(target);
                    if (k.size() != 1
                        || !transparent_expression(tree.get(target).symbol))
                    {
                        break;
                    }
                    target = k[0];
                }
                b.assignment_target = target;
                (void)expression(tree, e, scope, b);
                b.assignment_target = {};
                full.finish();
            }
            return;
        }
        if (s == "jump-statement")
        {
            if (auto cr = tree.direct(n, "coroutine-return-statement"))
            {
                statement(tree, cr, scope, f);
                return;
            }
            if (k.empty())
            {
                fail(Error::Conflict, "empty jump");
            }
            auto keyword = tree.spelling(k[0]);
            if (keyword == "return")
            {
                if (active_coroutine_)
                {
                    fail(
                        Error::Type,
                        "return statement not allowed in coroutine; use "
                        "co_return"
                    );
                }
                auto e = tree.direct(n, "expr-or-braced-init-list");
                if (f.deducing_return)
                {
                    if (!e)
                    {
                        if (!f.deduced_return_type)
                        {
                            f.deduced_return_type =
                                types_.builtin(Builtin::Void);
                        }
                        else if (!types_.is_void(f.deduced_return_type))
                        {
                            fail(
                                Error::Type,
                                "inconsistent deduced return types"
                            );
                        }
                    }
                    else
                    {
                        FullExpression full(*this, b);
                        auto   x = sequenced_root_expression(tree, e, scope, b);
                        TypeId rt;
                        if (f.decltype_auto)
                        {
                            auto core = e;
                            for (std::size_t i = 0; i < opt_.depth; ++i)
                            {
                                auto ck = tree.kids(core);
                                if (ck.size() == 1
                                    && transparent_expression(
                                        tree.get(core).symbol
                                    ))
                                {
                                    core = ck[0];
                                    continue;
                                }
                                break;
                            }
                            auto cs = tree.get(core).symbol;
                            if (cs == "id-expression" || cs == "unqualified-id"
                                || (cs == "Token"
                                    && tree.get(core).token
                                           == Token::Identifier))
                            {
                                auto id = unique_syntax(tree, core, scope);
                                rt      = scopes_.get(id).type;
                            }
                            else
                            {
                                rt = x.expr.category == Category::PRValue
                                         ? x.expr.type
                                         : types_.ref(
                                               x.expr.type,
                                               x.expr.category
                                                   == Category::LValue
                                           );
                            }
                        }
                        else
                        {
                            rt = types_.unqualify(decay(types_, x.expr.type));
                            if (types_.reference(f.result))
                            {
                                auto rbase = types_.remove_reference(f.result);
                                bool is_lv =
                                    (types_.get(f.result).kind
                                     == TypeKind::LReference)
                                    || (x.expr.category == Category::LValue);
                                rt = types_.ref(
                                    types_.qualify(
                                        x.expr.type,
                                        types_.get(rbase).cv
                                    ),
                                    is_lv
                                );
                            }
                        }
                        if (!f.deduced_return_type)
                        {
                            f.deduced_return_type = rt;
                        }
                        else if (f.deduced_return_type != rt)
                        {
                            fail(
                                Error::Type,
                                "inconsistent deduced return types"
                            );
                        }
                        full.finish();
                    }
                    return;
                }
                if (!e)
                {
                    if (!types_.is_void(f.result))
                    {
                        fail(Error::Type, "non-void return requires value");
                    }
                    function_return(f);
                }
                else if (types_.get(f.result).kind == TypeKind::Record)
                {
                    if (f.sret_object == vm::invalid)
                    {
                        fail(
                            Error::Conflict,
                            "missing sret destination for record return"
                        );
                    }
                    FullExpression full(*this, b);
                    if (auto braces = tree.direct(e, "braced-init-list"))
                    {
                        initialize_object_impl(
                            tree,
                            f.sret_object,
                            {braces, true, false, true},
                            scope,
                            b
                        );
                    }
                    else
                    {
                        initialize_object_impl(
                            tree,
                            f.sret_object,
                            {e, false, false, true},
                            scope,
                            b
                        );
                    }
                    full.finish();
                    cleanup(b, 0);
                    b.emit({.op = vm::Op::ReturnVoid});
                }
                else
                {
                    FullExpression full(*this, b);
                    EvalExpr       x;
                    if (auto braces = tree.direct(e, "braced-init-list"))
                    {
                        if (!types_.arithmetic(f.result)
                            && types_.get(f.result).kind != TypeKind::Pointer)
                        {
                            fail(
                                Error::Unsupported,
                                "list return requires scalar result"
                            );
                        }
                        auto items = list_elements(tree, braces);
                        if (items.size() > 1)
                        {
                            fail(
                                Error::Type,
                                "too many scalar return initializers"
                            );
                        }
                        if (items.empty())
                        {
                            x = {{f.result}, zero_value(b, f.result)};
                        }
                        else
                        {
                            auto item = clause_init(tree, items.front());
                            if (item.list || !item.expression)
                            {
                                fail(
                                    Error::Unsupported,
                                    "nested return initializer"
                                );
                            }
                            x = expression(tree, item.expression, scope, b);
                            check_narrowing(
                                tree,
                                item.expression,
                                scope,
                                x.expr.type,
                                f.result
                            );
                        }
                    }
                    else
                    {
                        x = sequenced_root_expression(tree, e, scope, b);
                    }
                    if (types_.is_void(f.result))
                    {
                        if (!types_.is_void(x.expr.type))
                        {
                            fail(
                                Error::Type,
                                "void return expression must be void"
                            );
                        }
                        full.finish();
                        function_return(f);
                    }
                    else
                    {
                        if (types_.reference(f.result)
                            && (x.expr.category == Category::PRValue
                                || x.temporary_root != vm::invalid))
                        {
                            fail(
                                Error::Lifetime,
                                "reference return binds a temporary"
                            );
                        }
                        auto mark = b.temporaries.size();
                        auto r    = converted(b, x, f.result);
                        if (types_.reference(f.result)
                            && b.temporaries.size() != mark)
                        {
                            fail(
                                Error::Lifetime,
                                "reference return binds a converted temporary"
                            );
                        }
                        auto saved = b.reg();
                        b.move(saved, r);
                        full.finish();
                        function_return(f, saved);
                    }
                }
                return;
            }
            if ((keyword == "break" || keyword == "continue")
                && (k.size() == 2 || k.size() == 3))
            {
                bool        named = k.size() == 3;
                std::string label;
                if (named)
                {
                    if (graph_->profile().version
                            != ast::LanguageVersion::Cpp29Draft
                        || tree.get(k[1]).token != Token::Identifier)
                    {
                        fail(Error::Type, "invalid named jump");
                    }
                    label = tree.identifier(k[1]);
                }
                auto frame = f.loops.rbegin();
                auto match = static_cast<LoopLabel const*>(nullptr);
                for (; frame != f.loops.rend(); ++frame)
                {
                    if (keyword == "continue" && frame->switch_)
                    {
                        continue;
                    }
                    if (!named)
                    {
                        break;
                    }
                    auto found = std::ranges::find_if(
                        frame->labels,
                        [&](LoopLabel const& l)
                        {
                            return l.name == label;
                        }
                    );
                    if (found != frame->labels.end())
                    {
                        match = &*found;
                        break;
                    }
                }
                if (frame == f.loops.rend())
                {
                    fail(
                        Error::Type,
                        named ? "named jump has no enclosing matching target"
                        : keyword == "continue" ? "continue outside loop"
                                                : "jump outside loop or switch"
                    );
                }
                if (match)
                {
                    publish(n, NamedJumpTarget, st::Value::node(match->syntax));
                    publish(
                        k[1],
                        st::Field(st::Facet::Binding),
                        st::Value::node(match->syntax)
                    );
                }
                cleanup(b, frame->lifetime_depth);
                if (keyword == "continue")
                {
                    auto at =
                        b.emit({.op = vm::Op::Jump, .aux = frame->continue_pc});
                    if (frame->continue_pc == vm::invalid)
                    {
                        frame->continues.push_back(at);
                    }
                }
                else
                {
                    frame->breaks.push_back(b.emit({.op = vm::Op::Jump}));
                }
                return;
            }
            if (keyword == "goto" && k.size() == 3
                && tree.get(k[1]).token == Token::Identifier)
            {
                auto lname = tree.identifier(k[1]);
                auto git   = f.goto_labels.find(lname);
                if (git != f.goto_labels.end())
                {
                    cleanup(b, git->second.second);
                    b.emit({.op = vm::Op::Jump, .aux = git->second.first});
                }
                else
                {
                    auto jpc = b.emit({.op = vm::Op::Jump, .aux = 0});
                    f.pending_gotos.push_back(
                        {jpc, b.object_scopes.size(), lname}
                    );
                }
                return;
            }
            fail(Error::Unsupported, "unsupported jump statement");
        }
        if (s == "selection-statement")
        {
            if (tree.spelling(k[0]) == "switch")
            {
                switch_statement(tree, n, scope, f);
                return;
            }
            if (tree.spelling(k[0]) != "if")
            {
                fail(Error::Unsupported, "selection statement");
            }
            auto        inner = scopes_.create(tree.get(n).span.file, scope);
            ObjectScope life(*this, b);
            init_statement(tree, tree.direct(n, "init-statement"), inner, f);
            bool constexpr_ = false, consteval_ = false, negate = false;
            for (auto v : k)
            {
                auto q = tree.unwrap_optional(v);
                if (q && tree.get(q).leaf())
                {
                    auto t = tree.get(q).token;
                    constexpr_ |= t == Token::KwConstexpr;
                    consteval_ |= t == Token::KwConsteval;
                    negate |= t == Token::LogicalNot;
                }
            }
            auto condition = tree.direct(n, "condition"),
                 yes       = tree.direct(
                     n,
                     consteval_ ? "compound-statement" : "statement"
                 );
            if (!yes || (!consteval_ && !condition))
            {
                fail(Error::Conflict, "if shape");
            }
            if (constexpr_)
            {
                if (tree.direct(condition, "condition-declaration"))
                {
                    fail(Error::Unsupported, "constexpr condition declaration");
                }
                auto x = constant_expression(tree, condition, inner, true);
                if (x.truth())
                {
                    scoped_statement(tree, yes, inner, f);
                }
                else if (auto e = tree.direct(n, "else-clause"))
                {
                    auto other = tree.direct(e, "statement");
                    if (!other)
                    {
                        other = tree.direct(e, "compound-statement");
                    }
                    if (!other)
                    {
                        fail(Error::Conflict, "else body");
                    }
                    scoped_statement(tree, other, inner, f);
                }
                life.close();
                scopes_.close(inner);
                return;
            }
            std::uint32_t test;
            if (consteval_)
            {
                test = b.reg();
                b.emit({.op = vm::Op::IsConsteval, .dst = test});
                if (negate)
                {
                    test = b.unary(vm::Op::Not, test);
                }
            }
            else
            {
                auto x = condition_expression(tree, condition, inner, f);
                if (!scalar(types_, decay(types_, x.expr.type)))
                {
                    fail(Error::Type, "non-scalar condition");
                }
                test = value_reg(b, x);
            }
            auto branch = b.emit({.op = vm::Op::Branch, .a = test});
            auto first  = b.pc();
            auto old    = b.immediate_context;
            if (consteval_ && !negate)
            {
                b.immediate_context = true;
            }
            scoped_statement(tree, yes, inner, f);
            b.immediate_context = old;
            auto jump           = b.emit({.op = vm::Op::Jump});
            auto second         = b.pc();
            if (auto e = tree.direct(n, "else-clause"))
            {
                auto other = tree.direct(e, "statement");
                if (!other)
                {
                    other = tree.direct(e, "compound-statement");
                }
                if (!other)
                {
                    fail(Error::Conflict, "else body");
                }
                if (consteval_ && negate)
                {
                    b.immediate_context = true;
                }
                scoped_statement(tree, other, inner, f);
                b.immediate_context = old;
            }
            auto end           = b.pc();
            b.code[branch].b   = first;
            b.code[branch].aux = second;
            b.code[jump].aux   = end;
            life.close();
            scopes_.close(inner);
            return;
        }
        if (s == "iteration-statement" && tree.spelling(k[0]) == "while")
        {
            auto cond = tree.direct(n, "condition"),
                 body = tree.direct(n, "statement");
            if (!cond || !body)
            {
                fail(Error::Conflict, "while shape");
            }
            auto        inner = scopes_.create(tree.get(n).span.file, scope);
            ObjectScope life(*this, b);
            auto        start = b.pc();
            auto        x     = condition_expression(tree, cond, inner, f);
            if (!scalar(types_, decay(types_, x.expr.type)))
            {
                fail(Error::Type, "non-scalar while condition");
            }
            auto branch = b.emit({.op = vm::Op::Branch, .a = value_reg(b, x)});
            auto first  = b.pc();
            push_loop(f, {vm::invalid, {}, {}, b.object_scopes.size()});
            scoped_statement(tree, body, inner, f);
            auto next = b.pc();
            for (auto at : f.loops.back().continues)
            {
                b.code[at].aux = next;
            }
            cleanup(b, b.object_scopes.size() - 1);
            b.emit({.op = vm::Op::Jump, .aux = start});
            auto end           = b.pc();
            b.code[branch].b   = first;
            b.code[branch].aux = end;
            for (auto at : f.loops.back().breaks)
            {
                b.code[at].aux = end;
            }
            f.loops.pop_back();
            life.close();
            scopes_.close(inner);
            return;
        }
        if (s == "iteration-statement" && tree.spelling(k[0]) == "do")
        {
            auto cond = tree.direct(n, "expression"),
                 body = tree.direct(n, "statement");
            if (!cond || !body)
            {
                fail(Error::Conflict, "do shape");
            }
            auto start = b.pc();
            push_loop(f, {vm::invalid, {}, {}, b.object_scopes.size()});
            scoped_statement(tree, body, scope, f);
            auto test = b.pc();
            auto x    = full_value_expression(tree, cond, scope, b, true);
            if (!scalar(types_, decay(types_, x.expr.type)))
            {
                fail(Error::Type, "non-scalar do condition");
            }
            auto branch = b.emit(
                {.op = vm::Op::Branch, .a = value_reg(b, x), .b = start}
            );
            auto end           = b.pc();
            b.code[branch].aux = end;
            for (auto at : f.loops.back().breaks)
            {
                b.code[at].aux = end;
            }
            for (auto at : f.loops.back().continues)
            {
                b.code[at].aux = test;
            }
            f.loops.pop_back();
            return;
        }
        if (s == "iteration-statement" && tree.spelling(k[0]) == "for")
        {
            auto init = tree.direct(n, "init-statement"),
                 cond = tree.direct(n, "condition"),
                 inc  = tree.direct(n, "expression"),
                 body = tree.direct(n, "statement");
            if (tree.direct(n, "for-range-declaration"))
            {
                range_for_statement(tree, n, scope, f);
                return;
            }
            if (!init || !body)
            {
                fail(Error::Unsupported, "for statement shape");
            }
            auto        inner = scopes_.create(tree.get(n).span.file, scope);
            ObjectScope life(*this, b);
            init_statement(tree, init, inner, f);
            ObjectScope iteration(*this, b);
            auto        start = b.pc();
            auto        test = cond ? condition_expression(tree, cond, inner, f)
                                    : EvalExpr{
                                          {types_.builtin(Builtin::Bool)},
                                          b.integer(Integer::truth(true))
                                      };
            if (!scalar(types_, decay(types_, test.expr.type)))
            {
                fail(Error::Type, "non-scalar for condition");
            }
            auto branch =
                b.emit({.op = vm::Op::Branch, .a = value_reg(b, test)});
            auto next = b.pc();
            if (inc)
            {
                FullExpression full(*this, b);
                auto           target = inc;
                for (std::size_t i = 0; i < opt_.depth; ++i)
                {
                    auto c = tree.kids(target);
                    if (c.size() != 1
                        || !transparent_expression(tree.get(target).symbol))
                    {
                        break;
                    }
                    target = c[0];
                }
                b.assignment_target = target;
                (void)expression(tree, inc, inner, b);
                b.assignment_target = {};
                full.finish();
            }
            cleanup(b, b.object_scopes.size() - 1);
            b.emit({.op = vm::Op::Jump, .aux = start});
            auto first = b.pc();
            push_loop(f, {next, {}, {}, b.object_scopes.size()});
            scoped_statement(tree, body, inner, f);
            b.emit({.op = vm::Op::Jump, .aux = next});
            auto end           = b.pc();
            b.code[branch].b   = first;
            b.code[branch].aux = end;
            for (auto at : f.loops.back().breaks)
            {
                b.code[at].aux = end;
            }
            f.loops.pop_back();
            iteration.close();
            life.close();
            scopes_.close(inner);
            return;
        }
        fail(Error::Unsupported, "unimplemented statement production");
    }
}  // namespace light::sema
