// light::sema::Session - calls, lambdas, constant evaluation and conversions.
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

    Session::EvalExpr Session::lambda_value(
        Tree&    tree,
        NodeId   lambda,
        ScopeId  scope,
        Builder& caller
    )
    {
        auto intro    = tree.direct(lambda, "lambda-introducer"),
             decl     = tree.direct(lambda, "lambda-declarator"),
             body     = tree.direct(lambda, "compound-statement");
        auto tpl_list = tree.direct(lambda, "template-parameter-list");
        if (!intro || !body)
        {
            fail(Error::Conflict, "lambda shape");
        }
        auto captures = tree.direct(intro, "lambda-capture");
        bool noex = false, immediate = false, mutable_ = false, static_ = false,
             constant = true, explicit_constexpr = false;
        NodeId plist{}, trailing{};
        if (decl)
        {
            for (auto k : tree.kids(decl))
            {
                auto q = tree.unwrap_optional(k);
                if (!q)
                {
                    continue;
                }
                auto sym = tree.get(q).symbol;
                if (tree.get(q).leaf()
                    && (tree.spelling(q) == "(" || tree.spelling(q) == ")"))
                {
                    continue;
                }
                if (sym == "parameter-declaration-clause")
                {
                    plist = q;
                    continue;
                }
                if (sym == "trailing-return-type")
                {
                    trailing = q;
                    continue;
                }
                if (sym == "noexcept-specifier")
                {
                    auto c = tree.direct(q, "constant-expression");
                    noex = c ? constant_expression(tree, c, scope, true).truth()
                             : true;
                    continue;
                }
                if (sym == "lambda-specifier-seq")
                {
                    for (auto t : tree.tokens(q, 8))
                    {
                        auto v = tree.spelling(t);
                        if (v == "constexpr")
                        {
                            if (explicit_constexpr)
                            {
                                fail(
                                    Error::Type,
                                    "invalid repeated lambda specifier"
                                );
                            }
                            explicit_constexpr = true;
                            constant           = true;
                            continue;
                        }
                        bool* flag = v == "consteval" ? &immediate
                                     : v == "mutable" ? &mutable_
                                     : v == "static"  ? &static_
                                                      : nullptr;
                        if (!flag || *flag)
                        {
                            fail(
                                Error::Type,
                                "invalid repeated lambda specifier"
                            );
                        }
                        *flag = true;
                    }
                    continue;
                }
                if (sym == "requires-clause"
                    || sym == "attribute-specifier-seq")
                {
                    continue;
                }
            }
        }
        if ((explicit_constexpr && immediate) || (mutable_ && static_)
            || (static_ && captures))
        {
            fail(Error::Type, "conflicting lambda specifiers");
        }
        bool                  is_generic = bool(tpl_list);
        std::set<std::string> param_names;
        if (plist)
        {
            for (auto p : tree.collect(plist, "parameter-declaration", 4096))
            {
                auto sp = tree.direct(p, "decl-specifier-seq"),
                     dn = tree.direct(p, "declarator");
                if (sp)
                {
                    for (auto pt : tree.tokens(sp, 16))
                    {
                        if (tree.get(pt).token == Token::KwAuto)
                        {
                            is_generic = true;
                            break;
                        }
                    }
                }
                if (dn)
                {
                    auto ts = tree.tokens(dn, 16);
                    for (auto t : ts)
                    {
                        if (tree.get(t).token == Token::Identifier)
                        {
                            param_names.insert(tree.identifier(t));
                        }
                    }
                }
            }
        }

        struct CapInit
        {
            ClosureCapture cap;
            EvalExpr       val;
            std::uint32_t  addr_reg = vm::invalid;
        };

        std::vector<CapInit>            cap_inits;
        std::vector<ClosurePackCapture> pack_captures;
        std::set<std::string>           capture_names;
        bool                            captured_this = false;
        auto                            outer_local   = [&](SymbolId id)
        {
            return caller.locals.contains(id)
                   || caller.reference_locals.contains(id)
                   || caller.record_locals.contains(id);
        };
        auto add_this_capture = [&](NodeId syn)
        {
            if (captured_this)
            {
                return;
            }
            if (caller.this_object == vm::invalid)
            {
                fail(
                    Error::Type,
                    "cannot capture 'this' outside non-static member function"
                );
            }
            captured_this = true;
            auto this_rec = caller.objects.at(caller.this_object).type;
            auto ptr_t    = types_.pointer(this_rec);
            ClosureCapture c{"__this", syn, ptr_t, ptr_t, true, true};
            cap_inits.push_back(
                {std::move(c),
                 {{ptr_t}, caller.objects.at(caller.this_object).address},
                 caller.objects.at(caller.this_object).address}
            );
        };
        auto add_value_capture = [&](std::string name,
                                     NodeId      syntax,
                                     EvalExpr    x,
                                     bool        by_ref,
                                     bool        deduced)
        {
            if (name == "_")
            {
                if (!capture_names.insert(name).second)
                {
                    name = "__placeholder_" + std::to_string(cap_inits.size());
                }
            }
            else if (
                param_names.contains(name) || !capture_names.insert(name).second
            )
            {
                fail(
                    Error::Type,
                    "duplicate capture or capture/parameter name conflict"
                );
            }
            auto type = x.expr.type;
            if (deduced && !by_ref)
            {
                type = types_.unqualify(decay(types_, type));
            }
            if (by_ref)
            {
                std::uint32_t addr = x.address;
                if (addr == vm::invalid && x.object != vm::invalid)
                {
                    addr = caller.objects.at(x.object).address;
                }
                if (addr == vm::invalid && x.symbol
                    && caller.locals.contains(x.symbol))
                {
                    auto lo = allocate_object(caller, types_.unqualify(type));
                    addr    = caller.objects.at(lo).address;
                    caller.emit(
                        {.op = vm::Op::Store,
                         .a  = addr,
                         .b  = caller.locals.at(x.symbol)}
                    );
                    caller.reference_locals.emplace(x.symbol, addr);
                    caller.locals.erase(x.symbol);
                    if (!caller.object_scopes.empty())
                    {
                        caller.object_scopes.back().emplace_back(addr);
                    }
                }
                if (addr == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "reference capture requires addressable lvalue"
                    );
                }
                auto ptr_t = types_.pointer(types_.remove_reference(type));
                auto ref_t = types_.ref(types_.remove_reference(type), true);
                ClosureCapture
                    c{std::move(name), syntax, ptr_t, ref_t, true, false};
                cap_inits.push_back({std::move(c), {{ptr_t}, addr}, addr});
            }
            else
            {
                auto ftype = types_.unqualify(types_.remove_reference(type));
                auto vtype =
                    mutable_ ? ftype : types_.qualify(ftype, CV::Const);
                if (!types_.record(ftype)
                    && types_.get(ftype).kind != TypeKind::Array
                    && !types_.is_void(ftype)
                    && types_.get(ftype).kind != TypeKind::Function)
                {
                    auto snap = caller.reg();
                    caller.move(snap, value_reg(caller, x));
                    x = {{ftype}, snap};
                }
                ClosureCapture
                    c{std::move(name), syntax, ftype, vtype, false, false};
                cap_inits.push_back({std::move(c), x, vm::invalid});
            }
        };
        auto add_local_capture =
            [&](std::string name, NodeId syntax, SymbolId id, bool by_ref)
        {
            if (!outer_local(id))
            {
                fail(
                    Error::Type,
                    "capture must name enclosing automatic object"
                );
            }
            auto&    d    = scopes_.get(id);
            auto     type = types_.remove_reference(d.type);
            EvalExpr x{{type, Category::LValue}, vm::invalid, id};
            if (auto p = caller.record_locals.find(id);
                p != caller.record_locals.end())
            {
                x = object_expr(caller, p->second, type, Category::LValue);
            }
            else if (
                auto p = caller.reference_locals.find(id);
                p != caller.reference_locals.end()
            )
            {
                x.address = p->second;
            }
            else if (auto p = caller.locals.find(id); p != caller.locals.end())
            {
                x.reg = p->second;
            }
            add_value_capture(std::move(name), syntax, x, by_ref, false);
        };
        if (captures)
        {
            auto def  = tree.direct(captures, "capture-default");
            auto mode = def ? tree.single_spelling(def) : std::string{};
            if (def && (!scopes_.parent(scope) || namespace_scopes_.contains(scope)))
            {
                fail(Error::Type, "capture default outside block scope");
            }
            if (auto list = tree.direct(captures, "capture-list"))
            {
                for (auto cap :
                     tree.collect(list, "capture", opt_.max_region_nodes))
                {
                    auto simple = tree.direct(cap, "simple-capture"),
                         init   = tree.direct(cap, "init-capture");
                    auto node   = simple ? simple : init;
                    if (!node)
                    {
                        fail(Error::Conflict, "capture shape");
                    }
                    auto ts = tree.tokens(node, opt_.max_region_nodes);
                    if (simple && ts.size() == 1
                        && tree.get(ts[0]).token == Token::KwThis)
                    {
                        add_this_capture(ts[0]);
                        continue;
                    }
                    if (simple && ts.size() == 2 && tree.spelling(ts[0]) == "*"
                        && tree.get(ts[1]).token == Token::KwThis)
                    {
                        add_this_capture(ts[1]);
                        continue;
                    }
                    bool by_ref =
                        !ts.empty() && tree.spelling(ts.front()) == "&";
                    auto at = std::size_t(by_ref);
                    if (at >= ts.size()
                        || tree.get(ts[at]).token != Token::Identifier)
                    {
                        fail(Error::Unsupported, "unsupported lambda capture");
                    }
                    auto token = ts[at];
                    auto name  = tree.identifier(token);
                    if (simple)
                    {
                        if ((mode == "=" && !by_ref) || (mode == "&" && by_ref))
                            fail(Error::Type, "simple capture repeats the capture default");
                        add_local_capture(
                            name,
                            token,
                            single_name(tree, token, scope),
                            by_ref
                        );
                    }
                    else
                    {
                        auto initial = initializer_expression(
                            tree,
                            tree.direct(init, "initializer")
                        );
                        if (!initial.expression)
                        {
                            fail(Error::Unsupported, "empty init-capture");
                        }
                        auto value = initial.expression;
                        if (initial.list)
                        {
                            auto items = list_elements(tree, value);
                            if (items.size() != 1)
                            {
                                fail(
                                    Error::Unsupported,
                                    "initializer_list capture"
                                );
                            }
                            value = items.front();
                        }
                        auto x = expression(tree, value, scope, caller);
                        add_value_capture(name, token, x, by_ref, true);
                    }
                }
            }
            if (def)
            {
                for (auto tok : tree.tokens(body, opt_.max_region_nodes))
                {
                    if (tree.get(tok).token == Token::KwThis)
                    {
                        if (caller.this_object != vm::invalid)
                        {
                            add_this_capture(tok);
                        }
                        continue;
                    }
                    if (tree.get(tok).token != Token::Identifier)
                    {
                        continue;
                    }
                    auto name = tree.identifier(tok);
                    if (param_names.contains(name)
                        || capture_names.contains(name))
                    {
                        continue;
                    }
                    auto found =
                        lookup(scope, name, tree.get(intro).span.range.end());
                    if (found.status == Status::Valid
                        && found.symbols.size() == 1)
                    {
                        auto id = found.symbols.front();
                        if (auto rpit = runtime_packs_.find(id);
                            rpit != runtime_packs_.end()
                            && rpit->second.builder == &caller)
                        {
                            capture_names.insert(name);
                            auto& rp = rpit->second;
                            ClosurePackCapture
                                pc{name, tok, rp.types, {}, rp.field_names};
                            for (std::size_t j = 0; j < rp.types.size(); ++j)
                            {
                                auto        ev = pack_element(id, j, caller);
                                std::string ename =
                                    "__pack_" + name + "_" + std::to_string(j);
                                pc.capture_indices.push_back(cap_inits.size());
                                add_value_capture(
                                    std::move(ename),
                                    tok,
                                    ev,
                                    mode == "&",
                                    true
                                );
                            }
                            pack_captures.push_back(std::move(pc));
                            continue;
                        }
                        if (outer_local(id))
                        {
                            add_local_capture(name, tok, id, mode == "&");
                            continue;
                        }
                    }
                    if (caller.this_object != vm::invalid && !captured_this)
                    {
                        auto self_t =
                            caller.objects.at(caller.this_object).type;
                        auto mem = find_member(self_t, name);
                        if (mem.member || mem.method)
                        {
                            add_this_capture(tok);
                        }
                    }
                }
            }
        }
        // Materialize or reuse synthetic closure record type (for two-pass
        // deduced auto return)
        bool   cached_closure = false;
        TypeId closure_type{};
        NodeId entity{};
        if (active_closure_cache_)
        {
            if (auto cit = active_closure_cache_->find(lambda);
                cit != active_closure_cache_->end())
            {
                closure_type   = cit->second;
                entity         = types_.get(closure_type).entity;
                cached_closure = true;
            }
        }
        if (!cached_closure)
        {
            entity = graph_->create(ast::NodeKind::TypeId);
            raw_publish(
                entity,
                st::Field(st::Facet::SyntaxClosed),
                st::Value::boolean(true)
            );
            raw_publish(
                entity,
                st::Field(st::Facet::Binding),
                st::Value::node(lambda)
            );
            closure_type = types_.nominal(TypeKind::Record, entity);
            std::vector<RecordMember> fields;
            fields.reserve(cap_inits.size());
            std::vector<ClosureCapture> caps;
            caps.reserve(cap_inits.size());
            for (auto& ci : cap_inits)
            {
                auto fn_node = graph_->create(ast::NodeKind::FieldDeclaration);
                raw_publish(
                    fn_node,
                    st::Field(st::Facet::SyntaxClosed),
                    st::Value::boolean(true)
                );
                raw_publish(
                    fn_node,
                    st::Field(st::Facet::Binding),
                    st::Value::node(ci.cap.syntax ? ci.cap.syntax : lambda)
                );
                fields.push_back(
                    {ci.cap.name, ci.cap.field_type, fn_node, Access::Public}
                );
                caps.push_back(ci.cap);
            }
            (void)types_.define_record(closure_type, false, std::move(fields));
            auto mscope =
                scopes_.create(tree.get(lambda).span.file, scope, true);
            nominal_scopes_.emplace(entity, mscope);
            scopes_.complete_class(mscope);
            scopes_.close(mscope);

            std::set<SymbolId> captured_syms;
            for (auto& ci : cap_inits)
            {
                if (ci.cap.syntax)
                {
                    auto lk = lookup(
                        scope,
                        ci.cap.name,
                        tree.get(intro).span.range.end()
                    );
                    if (lk.status == Status::Valid && lk.symbols.size() == 1)
                    {
                        captured_syms.insert(lk.symbols.front());
                    }
                }
            }
            std::set<SymbolId> outer_set = caller.lambda_outer_locals;
            auto               add_uncap = [&](SymbolId oid)
            {
                if (captured_syms.contains(oid))
                {
                    return;
                }
                auto& od = scopes_.get(oid);
                if (od.constant && types_.integral(od.type)
                    && contains(types_.get(od.type).cv, CV::Const))
                {
                    return;
                }
                outer_set.insert(oid);
            };
            for (auto& [oid, _] : caller.locals)
            {
                add_uncap(oid);
            }
            for (auto& [oid, _] : caller.reference_locals)
            {
                add_uncap(oid);
            }
            for (auto& [oid, _] : caller.record_locals)
            {
                add_uncap(oid);
            }
            ClosureInfo info{
                lambda,
                tree.get(lambda).span.file,
                scope,
                tpl_list,
                decl,
                body,
                mutable_,
                is_generic,
                noex,
                immediate,
                constant,
                std::move(caps),
                std::move(pack_captures),
                closure_type,
                caller.this_object != vm::invalid
                    ? caller.objects.at(caller.this_object).type
                    : TypeId{},
                std::move(outer_set)
            };
            closure_types_.emplace(entity, std::move(info));
            if (active_closure_cache_)
            {
                active_closure_cache_->emplace(lambda, closure_type);
            }
        }
        auto& stored_ci = closure_types_.at(entity);

        // Allocate closure temporary object & initialize captured fields
        auto obj_id = temporary_object(caller, closure_type);
        for (std::size_t i = 0; i < cap_inits.size(); ++i)
        {
            auto  cid = caller.objects.at(obj_id).children.at(i);
            auto& ci  = cap_inits[i];
            if (ci.cap.by_ref)
            {
                initialize_leaf(
                    caller,
                    cid,
                    {{ci.cap.field_type}, ci.addr_reg}
                );
            }
            else if (types_.record(ci.cap.field_type))
            {
                if (ci.val.object != vm::invalid)
                {
                    auto oit = record_operations_.find(
                        types_.get(ci.cap.field_type).entity
                    );
                    if (auto* rr = types_.record(ci.cap.field_type);
                        rr && rr->traits.user_constructor
                        && oit != record_operations_.end())
                    {
                        copy_or_move_record(
                            caller,
                            cid,
                            ci.val,
                            oit->second,
                            {ci.cap.syntax, false, false, true}
                        );
                    }
                    else
                    {
                        copy_initialize_aggregate(caller, cid, ci.val.object);
                    }
                }
            }
            else
            {
                initialize_leaf(caller, cid, ci.val);
            }
        }
        caller.temporaries.push_back(obj_id);

        // For non-generic lambdas, immediately synthesize operator() and (if
        // captureless) function-pointer thunk!
        if (!cached_closure && !is_generic)
        {
            TypeId              ret_t{};
            std::vector<TypeId> ptypes;
            auto fid    = compile_closure_call(stored_ci, {}, ret_t, ptypes);
            auto fn_sig = types_.function(ret_t, ptypes, false, noex);
            Decl md{};
            md.name_token = lambda;
            md.type       = fn_sig;
            for (auto pt : ptypes)
            {
                md.parameters.push_back({lambda, {}, pt});
            }
            Method m{
                "operator()",
                lambda,
                body,
                lambda,
                std::move(md),
                Access::Public,
                mutable_ ? CV::None : CV::Const,
                0,
                constant,
                false,
                false,
                fid
            };
            record_methods_[entity].push_back(std::move(m));
            if (stored_ci.captures.empty())
            {
                // Static captureless thunk for implicit conversion to function
                // pointer `R(*)(Args...)`
                bool has_sret = !types_.reference(ret_t)
                                && types_.get(ret_t).kind == TypeKind::Record;
                Builder tb(opt_.lowering);
                tb.parameters =
                    std::uint32_t(ptypes.size() + (has_sret ? 1u : 0u));
                for (std::uint32_t pi = 0; pi < tb.parameters; ++pi)
                {
                    (void)tb.reg();
                }
                tb.object_scopes.emplace_back();
                auto dummy_obj = allocate_object(tb, closure_type);
                std::vector<std::uint32_t> call_args;
                call_args.push_back(tb.objects.at(dummy_obj).address);
                for (std::uint32_t pi = 0; pi < tb.parameters; ++pi)
                {
                    call_args.push_back(pi);
                }
                auto res = hidden_call(tb, fid, call_args);
                cleanup(tb, 0);
                tb.object_scopes.pop_back();
                if (types_.is_void(ret_t) || has_sret)
                {
                    tb.emit({.op = vm::Op::ReturnVoid});
                }
                else
                {
                    tb.emit({.op = vm::Op::Return, .a = res});
                }
                auto tid = std::uint32_t(functions_.size());
                {
                    std::vector<TypeId> ps;
                    for (auto pt : ptypes)
                    {
                        ps.push_back(
                            types_.get(pt).kind == TypeKind::Record
                                ? types_.pointer(pt)
                                : pt
                        );
                    }
                    if (has_sret)
                    {
                        ps.push_back(types_.pointer(ret_t));
                    }
                    function_params_[tid] = std::move(ps);
                    function_returns_[tid] =
                        has_sret ? types_.builtin(Builtin::Void) : ret_t;
                }
                functions_.push_back(std::move(tb).finish(constant));
                ++stats_.functions;
                captureless_lambda_thunks_.emplace(
                    entity,
                    std::pair{fn_sig, tid}
                );
            }
        }
        auto out = object_expr(caller, obj_id, closure_type, Category::PRValue);
        out.temporary_root = obj_id;
        return out;
    }

    std::uint32_t Session::compile_closure_call(
        ClosureInfo const&      ci,
        std::span<TypeId const> arg_types,
        TypeId&                 out_ret,
        std::vector<TypeId>&    out_params
    )
    {
        Tree   tree(*graph_, ci.file, opt_.max_region_nodes);
        NodeId plist{}, trailing{};
        if (ci.decl)
        {
            for (auto k : tree.kids(ci.decl))
            {
                auto q = tree.unwrap_optional(k);
                if (!q)
                {
                    continue;
                }
                auto sym = tree.get(q).symbol;
                if (sym == "parameter-declaration-clause")
                {
                    plist = q;
                }
                else if (sym == "trailing-return-type")
                {
                    trailing = q;
                }
            }
        }
        auto tscope = scopes_.create(ci.file, ci.scope);

        struct CloseTScope
        {
            Scopes& s;
            ScopeId id;

            ~CloseTScope()
            {
                s.close(id);
            }
        } close_tscope{scopes_, tscope};

        BoundTypes   bound(*this);
        PackBindings pack_bindings(*this);
        // Bind template parameters for C++20 templated lambdas
        // (`[&]<std::size_t... Is>(index_sequence<Is...>)` or
        // `[n]<ranges::range R>(R&& r)`)
        if (ci.tpl_list)
        {
            auto tps = tree.collect(
                ci.tpl_list,
                "template-parameter",
                opt_.templates.arguments
            );
            auto pdecls =
                plist ? tree.collect(plist, "parameter-declaration", 4096)
                      : std::vector<NodeId>{};
            for (std::size_t ti = 0; ti < tps.size(); ++ti)
            {
                auto tp_node = tps[ti];
                if (auto tp = tree.direct(tp_node, "type-parameter"))
                {
                    auto k       = tree.tokens(tp, 64);
                    bool is_pack = std::ranges::any_of(
                        k,
                        [&](auto t)
                        {
                            return tree.get(t).token == Token::Ellipsis;
                        }
                    );
                    NodeId ntok{};
                    for (auto it_k = k.rbegin(); it_k != k.rend(); ++it_k)
                    {
                        if (tree.get(*it_k).token == Token::Identifier)
                        {
                            ntok = *it_k;
                            break;
                        }
                    }
                    std::string pname = ntok ? tree.identifier(ntok)
                                             : ("$lt" + std::to_string(ti));
                    if (!is_pack && ti < arg_types.size())
                    {
                        bound.add(scopes_.declare(
                            tscope,
                            {pname,
                             NameKind::Type,
                             types_.unqualify(
                                 types_.remove_reference(arg_types[ti])
                             ),
                             tp,
                             ci.file,
                             0}
                        ));
                    }
                }
                else if (
                    auto vp = tree.direct(tp_node, "parameter-declaration")
                )
                {
                    auto ds      = tree.tokens(vp, 64);
                    bool is_pack = std::ranges::any_of(
                        ds,
                        [&](auto t)
                        {
                            return tree.get(t).token == Token::Ellipsis;
                        }
                    );
                    NodeId ntok{};
                    for (auto it_k = ds.rbegin(); it_k != ds.rend(); ++it_k)
                    {
                        if (tree.get(*it_k).token == Token::Identifier)
                        {
                            ntok = *it_k;
                            break;
                        }
                    }
                    std::string pname = ntok ? tree.identifier(ntok)
                                             : ("$lv" + std::to_string(ti));
                    if (is_pack)
                    {
                        // Deduce NTTP pack `Is...` from matching
                        // `index_sequence<Is...>` argument's
                        // `record_specialization_info_`!
                        std::vector<templates::Argument> deduced_pack;
                        for (auto at : arg_types)
                        {
                            auto ut =
                                types_.unqualify(types_.remove_reference(at));
                            if (auto sit = record_specialization_info_.find(ut);
                                sit != record_specialization_info_.end())
                            {
                                for (auto& sa : sit->second.args)
                                {
                                    if (sa.kind == templates::ArgKind::Value)
                                    {
                                        deduced_pack.push_back(sa);
                                    }
                                }
                                break;
                            }
                        }
                        auto psym = scopes_.declare(
                            tscope,
                            {pname,
                             NameKind::Variable,
                             size_type(),
                             vp,
                             ci.file,
                             0}
                        );
                        pack_bindings.add(psym, deduced_pack);
                    }
                }
            }
        }
        // Parse parameter declarations (resolving `auto`, `const auto&`,
        // `auto&&` from `arg_types`)
        std::vector<Param> params;
        out_params.clear();
        {
            std::optional<SuppressPublish> gen_sp;
            if (ci.is_generic)
            {
                gen_sp.emplace(*this);
            }
            if (plist)
            {
                auto pdecls =
                    tree.collect(plist, "parameter-declaration", 4096);
                for (std::size_t pi = 0; pi < pdecls.size(); ++pi)
                {
                    auto p  = pdecls[pi];
                    auto sp = tree.direct(p, "decl-specifier-seq"),
                         dn = tree.direct(p, "declarator");
                    if (!dn)
                    {
                        dn = tree.direct(p, "abstract-declarator");
                    }
                    auto spec = specifiers(tree, sp, tscope);
                    if (spec.automatic)
                    {
                        if (pi >= arg_types.size())
                        {
                            fail(
                                Error::Type,
                                "generic lambda argument count mismatch"
                            );
                        }
                        TypeId base_arg = types_.unqualify(
                            types_.remove_reference(arg_types[pi])
                        );
                        TypeId placeholder =
                            types_.nominal(TypeKind::Dependent, p);
                        auto   pd = declarator(tree, dn, placeholder, tscope);
                        auto&  dt = types_.get(pd.type);
                        TypeId concrete = types_.qualify(base_arg, spec.cv);
                        if (dt.kind == TypeKind::LReference)
                        {
                            concrete = types_.ref(
                                types_.qualify(
                                    types_.remove_reference(arg_types[pi]),
                                    spec.cv
                                ),
                                true
                            );
                        }
                        else if (dt.kind == TypeKind::RReference)
                        {
                            bool is_lv =
                                (types_.get(arg_types[pi]).kind
                                 == TypeKind::LReference);
                            concrete = types_.ref(
                                types_.qualify(
                                    types_.remove_reference(arg_types[pi]),
                                    spec.cv
                                ),
                                is_lv
                            );
                        }
                        else if (dt.kind == TypeKind::Pointer)
                        {
                            concrete = types_.pointer(
                                types_.qualify(base_arg, spec.cv),
                                dt.cv
                            );
                        }
                        params.push_back({p, pd.name_token, concrete});
                        out_params.push_back(concrete);
                    }
                    else
                    {
                        auto pd = declarator(tree, dn, spec.type, tscope);
                        params.push_back({p, pd.name_token, pd.type});
                        out_params.push_back(pd.type);
                    }
                }
            }
            if (params.size() == 1 && !params.front().name_token
                && types_.is_void(params.front().type))
            {
                params.clear();
                out_params.clear();
            }
            TypeId explicit_ret{};
            if (trailing)
            {
                explicit_ret = type_id(
                    tree,
                    tree.direct(trailing, "nofun-type-id"),
                    tscope
                );
            }
            (void)explicit_ret;
        }
        TypeId explicit_ret{};
        if (trailing)
        {
            SuppressPublish sp_tr(*this);
            explicit_ret =
                type_id(tree, tree.direct(trailing, "nofun-type-id"), tscope);
        }

        auto bind_closure_frame = [&](Builder&                       b,
                                      ScopeId                        inner,
                                      std::uint32_t                  self_reg,
                                      std::span<std::uint32_t const> pregs,
                                      std::vector<SymbolId>& bound_rpacks)
        {
            auto self_obj = project_object(b, ci.closure_type, self_reg);
            for (std::size_t i = 0; i < ci.captures.size(); ++i)
            {
                auto& cap        = ci.captures[i];
                auto  field_obj  = b.objects.at(self_obj).children.at(i);
                auto  field_addr = b.objects.at(field_obj).address;
                if (cap.is_this)
                {
                    auto tp = b.reg();
                    b.emit({.op = vm::Op::Load, .dst = tp, .a = field_addr});
                    b.this_object = project_object(b, ci.this_record, tp);
                    continue;
                }
                if (cap.name.starts_with("__pack_"))
                {
                    continue;
                }
                auto sym = scopes_.declare(
                    inner,
                    {cap.name,
                     NameKind::Variable,
                     cap.var_type,
                     cap.syntax ? cap.syntax : ci.lambda,
                     ci.file,
                     0}
                );
                if (cap.by_ref)
                {
                    auto ptr_r = b.reg();
                    b.emit({.op = vm::Op::Load, .dst = ptr_r, .a = field_addr});
                    auto base = types_.remove_reference(cap.var_type);
                    if (types_.record(base))
                    {
                        b.record_locals.emplace(
                            sym,
                            project_object(b, base, ptr_r)
                        );
                    }
                    else
                    {
                        b.reference_locals.emplace(sym, ptr_r);
                    }
                }
                else
                {
                    if (types_.record(cap.field_type))
                    {
                        b.record_locals.emplace(sym, field_obj);
                    }
                    else
                    {
                        b.reference_locals.emplace(sym, field_addr);
                    }
                }
            }
            for (auto& pc : ci.pack_captures)
            {
                auto psym = scopes_.declare(
                    inner,
                    {pc.name,
                     NameKind::Variable,
                     types_.nominal(
                         TypeKind::Dependent,
                         pc.syntax ? pc.syntax : ci.lambda
                     ),
                     pc.syntax ? pc.syntax : ci.lambda,
                     ci.file,
                     0}
                );
                RuntimePack rp{&b, 0, pc.types, {}, {}, pc.field_names};
                for (std::size_t j = 0; j < pc.capture_indices.size(); ++j)
                {
                    std::size_t ci_idx = pc.capture_indices[j];
                    auto&       cap    = ci.captures[ci_idx];
                    auto field_obj = b.objects.at(self_obj).children.at(ci_idx);
                    auto field_addr = b.objects.at(field_obj).address;
                    auto et         = pc.types[j];
                    if (cap.by_ref)
                    {
                        auto ptr_r = b.reg();
                        b.emit(
                            {.op = vm::Op::Load, .dst = ptr_r, .a = field_addr}
                        );
                        rp.addresses.push_back(ptr_r);
                        rp.objects.push_back(
                            types_.record(et) ? project_object(b, et, ptr_r)
                                              : vm::invalid
                        );
                    }
                    else
                    {
                        rp.addresses.push_back(field_addr);
                        rp.objects.push_back(
                            types_.record(et) ? field_obj : vm::invalid
                        );
                    }
                }
                runtime_packs_.emplace(psym, std::move(rp));
                bound_rpacks.push_back(psym);
            }
            for (std::size_t i = 0; i < params.size(); ++i)
            {
                auto& p = params[i];
                if (!p.name_token)
                {
                    continue;
                }
                auto sym = scopes_.declare(
                    inner,
                    {tree.identifier(p.name_token),
                     NameKind::Variable,
                     p.type,
                     p.syntax,
                     ci.file,
                     0}
                );
                if (types_.reference(p.type))
                {
                    auto base = types_.remove_reference(p.type);
                    if (types_.record(base))
                    {
                        b.record_locals.emplace(
                            sym,
                            project_object(b, base, pregs[i])
                        );
                    }
                    else
                    {
                        b.reference_locals.emplace(sym, pregs[i]);
                    }
                }
                else if (types_.record(p.type))
                {
                    auto src = project_object(b, p.type, pregs[i]);
                    auto dst = allocate_object(b, p.type);
                    copy_initialize_aggregate(b, dst, src);
                    b.record_locals.emplace(sym, dst);
                    b.object_scopes.back().emplace_back(dst, true);
                }
                else
                {
                    auto lo   = allocate_object(b, p.type);
                    auto addr = b.objects.at(lo).address;
                    b.emit({.op = vm::Op::Store, .a = addr, .b = pregs[i]});
                    b.reference_locals.emplace(sym, addr);
                    b.object_scopes.back().emplace_back(addr);
                }
            }
        };

        // Determine return type (via explicit trailing return or trial pass)
        std::map<NodeId, TypeId>         closure_cache;
        std::optional<ClosureCacheGuard> closure_cache_guard;
        TypeId                           result = explicit_ret;
        if (!result)
        {
            closure_cache_guard.emplace(*this, closure_cache);
            auto    trial_inner = scopes_.create(ci.file, tscope);
            Builder tb(opt_.lowering);
            tb.immediate_context              = ci.immediate;
            tb.lambda_outer_locals            = ci.outer_locals;
            auto                       self_r = tb.reg();
            std::vector<std::uint32_t> pregs;
            for (std::size_t i = 0; i < params.size(); ++i)
            {
                pregs.push_back(tb.reg());
            }
            tb.parameters = std::uint32_t(1 + params.size());
            tb.object_scopes.emplace_back();
            std::vector<SymbolId> trial_rpacks;

            struct ClearRPacks
            {
                std::map<SymbolId, RuntimePack>& m;
                std::vector<SymbolId>&           ids;

                ~ClearRPacks()
                {
                    for (auto id : ids)
                    {
                        m.erase(id);
                    }
                }
            } clear_trial_rp{runtime_packs_, trial_rpacks};

            bind_closure_frame(tb, trial_inner, self_r, pregs, trial_rpacks);
            FunctionContext tf{
                types_.nominal(TypeKind::Dependent, ci.lambda),
                tb,
                {},
                ci.constant || ci.immediate
            };
            tf.deducing_return = true;
            {
                SuppressPublish sp_guard(*this);
                statement(tree, ci.body, trial_inner, tf);
            }
            scopes_.close(trial_inner);
            result = tf.deduced_return_type ? tf.deduced_return_type
                                            : types_.builtin(Builtin::Void);
        }
        out_ret = result;

        // Compile concrete operator() body
        bool    has_sret = !types_.reference(result)
                           && types_.get(result).kind == TypeKind::Record;
        auto    inner    = scopes_.create(ci.file, tscope);
        Builder frame(opt_.lowering);
        frame.immediate_context           = ci.immediate;
        frame.lambda_outer_locals         = ci.outer_locals;
        auto                       self_r = frame.reg();
        std::vector<std::uint32_t> pregs;
        for (std::size_t i = 0; i < params.size(); ++i)
        {
            pregs.push_back(frame.reg());
        }
        std::uint32_t sret_r = has_sret ? frame.reg() : vm::invalid;
        frame.parameters =
            std::uint32_t(1 + params.size() + (has_sret ? 1u : 0u));
        frame.object_scopes.emplace_back();
        if (ci.noex)
        {
            frame.emit({.op = vm::Op::NoexceptBoundary});
        }
        std::vector<SymbolId> frame_rpacks;

        struct ClearRPacks
        {
            std::map<SymbolId, RuntimePack>& m;
            std::vector<SymbolId>&           ids;

            ~ClearRPacks()
            {
                for (auto id : ids)
                {
                    m.erase(id);
                }
            }
        } clear_frame_rp{runtime_packs_, frame_rpacks};

        bind_closure_frame(frame, inner, self_r, pregs, frame_rpacks);
        FunctionContext ctx{result, frame, {}, ci.constant || ci.immediate};
        if (has_sret)
        {
            ctx.sret_object = project_object(frame, result, sret_r);
        }
        if (ci.is_generic)
        {
            SuppressPublish sp_guard(*this);
            statement(tree, ci.body, inner, ctx);
        }
        else
        {
            statement(tree, ci.body, inner, ctx);
        }
        cleanup(frame, 0);
        frame.object_scopes.pop_back();
        if (types_.is_void(result) || has_sret)
        {
            frame.emit({.op = vm::Op::ReturnVoid});
        }
        else
        {
            frame.emit({.op = vm::Op::NonConstant});
        }
        scopes_.close(inner);
        if (functions_.size() >= opt_.max_functions)
        {
            fail(Error::Budget, "lambda function budget");
        }
        auto fid = std::uint32_t(functions_.size());
        {
            std::vector<TypeId> ps{types_.pointer(ci.closure_type)};
            for (auto pt : out_params)
            {
                ps.push_back(
                    types_.get(pt).kind == TypeKind::Record ? types_.pointer(pt)
                                                            : pt
                );
            }
            if (has_sret)
            {
                ps.push_back(types_.pointer(result));
            }
            function_params_[fid] = std::move(ps);
            function_returns_[fid] =
                has_sret ? types_.builtin(Builtin::Void) : result;
        }
        functions_.push_back(
            std::move(frame).finish(ci.constant || ci.immediate)
        );
        ++stats_.functions;
        return fid;
    }

    Session::EvalExpr Session::invoke_closure(
        Tree&           tree,
        NodeId          call_node,
        EvalExpr const& receiver,
        ScopeId         scope,
        Builder&        caller
    )
    {
        auto  ent = types_.get(types_.unqualify(receiver.expr.type)).entity;
        auto& ci  = closure_types_.at(ent);
        std::vector<EvalExpr> values;
        if (auto list = tree.direct(call_node, "expression-list"))
        {
            auto init = tree.direct(list, "initializer-list");
            if (init)
            {
                for (auto [a, expand] : argument_items(
                         tree,
                         init,
                         "initializer-list",
                         "initializer-clause"
                     ))
                {
                    if (expand)
                    {
                        for (auto& ev :
                             expand_pack_argument(tree, a, scope, caller))
                        {
                            values.push_back(std::move(ev));
                        }
                        continue;
                    }
                    values.push_back(expression(tree, a, scope, caller));
                }
            }
        }
        if (!ci.is_generic && has_method(receiver.expr.type, "operator()"))
        {
            return invoke_method(
                caller,
                receiver,
                method_set(receiver.expr.type, "operator()"),
                values
            );
        }
        std::vector<TypeId> arg_types;
        arg_types.reserve(values.size());
        for (auto& v : values)
        {
            auto at = v.expr.type;
            if (v.expr.category == Category::LValue)
            {
                at = types_.ref(at, true);
            }
            arg_types.push_back(at);
        }
        auto                key = std::pair{ent, arg_types};
        std::uint32_t       fid = vm::invalid;
        TypeId              ret_t{};
        std::vector<TypeId> param_types;
        if (auto it = closure_specializations_.find(key);
            it != closure_specializations_.end())
        {
            fid                = it->second.first;
            ret_t              = it->second.second;
            auto fp            = function_params_.at(fid);
            bool has_sret      = !types_.reference(ret_t)
                                 && types_.get(ret_t).kind == TypeKind::Record;
            std::size_t pcount = fp.size() - 1 - (has_sret ? 1u : 0u);
            for (std::size_t i = 0; i < pcount; ++i)
            {
                param_types.push_back(fp[i + 1]);
            }
        }
        else
        {
            fid = compile_closure_call(ci, arg_types, ret_t, param_types);
            closure_specializations_.emplace(
                std::move(key),
                std::pair{fid, ret_t}
            );
        }
        bool has_sret = !types_.reference(ret_t)
                        && types_.get(ret_t).kind == TypeKind::Record;
        std::vector<std::uint32_t> call_args;
        call_args.push_back(
            receiver.address != vm::invalid
                ? receiver.address
                : caller.objects.at(receiver.object).address
        );
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            auto pt = i < param_types.size()
                          ? param_types[i]
                          : types_.unqualify(values[i].expr.type);
            if (types_.get(pt).kind == TypeKind::Record)
            {
                auto rid = values[i].object != vm::invalid
                               ? values[i].object
                               : record_source(caller, values[i], pt);
                call_args.push_back(caller.objects.at(rid).address);
            }
            else if (
                types_.get(pt).kind == TypeKind::Pointer
                && types_.record(values[i].expr.type)
                && values[i].object != vm::invalid
            )
            {
                call_args.push_back(
                    caller.objects.at(values[i].object).address
                );
            }
            else
            {
                call_args.push_back(converted(caller, values[i], pt));
            }
        }
        std::uint32_t sret_obj = vm::invalid;
        if (has_sret)
        {
            sret_obj = temporary_object(caller, ret_t);
            call_args.push_back(caller.objects.at(sret_obj).address);
        }
        auto dst = hidden_call(caller, fid, call_args);
        if (has_sret)
        {
            arm_destructor(caller, sret_obj);
            caller.temporaries.push_back(sret_obj);
            auto res = object_expr(caller, sret_obj, ret_t, Category::PRValue);
            res.temporary_root = sret_obj;
            return res;
        }
        auto rtype = types_.remove_reference(ret_t);
        auto rcat  = types_.reference(ret_t)
                         ? (types_.get(ret_t).kind == TypeKind::LReference
                                ? Category::LValue
                                : Category::XValue)
                         : Category::PRValue;
        if (types_.reference(ret_t))
        {
            if (types_.record(rtype))
            {
                return object_expr(
                    caller,
                    project_object(caller, rtype, dst),
                    rtype,
                    rcat
                );
            }
            return {{rtype, rcat}, vm::invalid, {}, dst};
        }
        return {{rtype, rcat}, dst};
    }

    Session::EvalExpr Session::lambda_call(
        Tree&    tree,
        NodeId   lambda,
        NodeId   call_node,
        ScopeId  scope,
        Builder& caller
    )
    {
        auto cv = lambda_value(tree, lambda, scope, caller);
        return invoke_closure(tree, call_node, cv, scope, caller);
    }

    bool Session::try_expand_interpolated_string(
        Tree&                  tree,
        NodeId                 arg_node,
        ScopeId                scope,
        Builder&               b,
        std::string&           fmt_out,
        std::vector<EvalExpr>& extra_vals
    )
    {
        auto lit = direct_string(tree, arg_node);
        if (!lit)
        {
            return false;
        }
        auto sdata = string_data(tree, lit);
        if (sdata.element != Builtin::Char)
        {
            return false;
        }
        std::string const& raw = sdata.bytes;
        if (raw.find('{') == std::string::npos)
        {
            return false;
        }
        std::string              rewritten;
        std::vector<std::string> exprs;
        rewritten.reserve(raw.size());
        std::size_t i = 0;
        while (i < raw.size())
        {
            if (raw[i] == '{')
            {
                if (i + 1 < raw.size() && raw[i + 1] == '{')
                {
                    rewritten += "{{";
                    i += 2;
                    continue;
                }
                std::size_t j      = i + 1;
                int         depth  = 1;
                bool        in_str = false;
                bool        in_chr = false;
                while (j < raw.size() && depth > 0)
                {
                    char ch = raw[j];
                    if (in_str)
                    {
                        if (ch == '\\' && j + 1 < raw.size())
                        {
                            j += 2;
                            continue;
                        }
                        if (ch == '"')
                        {
                            in_str = false;
                        }
                    }
                    else if (in_chr)
                    {
                        if (ch == '\\' && j + 1 < raw.size())
                        {
                            j += 2;
                            continue;
                        }
                        if (ch == '\'')
                        {
                            in_chr = false;
                        }
                    }
                    else
                    {
                        if (ch == '"')
                        {
                            in_str = true;
                        }
                        else if (ch == '\'')
                        {
                            in_chr = true;
                        }
                        else if (ch == '{')
                        {
                            ++depth;
                        }
                        else if (ch == '}')
                        {
                            --depth;
                        }
                    }
                    ++j;
                }
                if (depth != 0)
                {
                    rewritten += raw[i++];
                    continue;
                }
                std::string inside = raw.substr(i + 1, (j - 1) - (i + 1));
                // Find top-level format-spec ':' (not inside ternary '? ... :'
                // or '::' or nested delimiters)
                std::size_t spec_pos = std::string::npos;
                int         pdepth = 0, bdepth = 0, cdepth = 0, tdepth = 0;
                bool        qstr = false, qchr = false;
                for (std::size_t k = 0; k < inside.size(); ++k)
                {
                    char ch = inside[k];
                    if (qstr)
                    {
                        if (ch == '\\' && k + 1 < inside.size())
                        {
                            ++k;
                            continue;
                        }
                        if (ch == '"')
                        {
                            qstr = false;
                        }
                        continue;
                    }
                    if (qchr)
                    {
                        if (ch == '\\' && k + 1 < inside.size())
                        {
                            ++k;
                            continue;
                        }
                        if (ch == '\'')
                        {
                            qchr = false;
                        }
                        continue;
                    }
                    if (ch == '"')
                    {
                        qstr = true;
                        continue;
                    }
                    if (ch == '\'')
                    {
                        qchr = true;
                        continue;
                    }
                    if (ch == '(')
                    {
                        ++pdepth;
                    }
                    else if (ch == ')' && pdepth)
                    {
                        --pdepth;
                    }
                    else if (ch == '[')
                    {
                        ++bdepth;
                    }
                    else if (ch == ']' && bdepth)
                    {
                        --bdepth;
                    }
                    else if (ch == '{')
                    {
                        ++cdepth;
                    }
                    else if (ch == '}' && cdepth)
                    {
                        --cdepth;
                    }
                    else if (pdepth == 0 && bdepth == 0 && cdepth == 0)
                    {
                        if (ch == '?')
                        {
                            ++tdepth;
                        }
                        else if (ch == ':')
                        {
                            if (k + 1 < inside.size() && inside[k + 1] == ':')
                            {
                                ++k;
                                continue;
                            }
                            if (tdepth > 0)
                            {
                                --tdepth;
                            }
                            else
                            {
                                spec_pos = k;
                                break;
                            }
                        }
                    }
                }
                std::string expr_part = spec_pos == std::string::npos
                                            ? inside
                                            : inside.substr(0, spec_pos);
                std::string spec_part = spec_pos == std::string::npos
                                            ? std::string{}
                                            : inside.substr(spec_pos);
                auto        trim_s    = [](std::string s)
                {
                    std::size_t a = 0;
                    while (a < s.size()
                           && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r'
                               || s[a] == '\n'))
                    {
                        ++a;
                    }
                    std::size_t e = s.size();
                    while (e > a
                           && (s[e - 1] == ' ' || s[e - 1] == '\t'
                               || s[e - 1] == '\r' || s[e - 1] == '\n'))
                    {
                        --e;
                    }
                    return s.substr(a, e - a);
                };
                std::string trimmed    = trim_s(expr_part);
                bool        all_digits = !trimmed.empty()
                                         && std::ranges::all_of(
                                             trimmed,
                                             [](char c)
                                             {
                                          return c >= '0' && c <= '9';
                                             }
                                         );
                if (trimmed.empty() || all_digits)
                {
                    rewritten += raw.substr(i, j - i);
                }
                else
                {
                    rewritten += "{" + spec_part + "}";
                    exprs.push_back(std::move(trimmed));
                }
                i = j;
            }
            else
            {
                rewritten += raw[i++];
            }
        }
        if (exprs.empty())
        {
            return false;
        }
        auto point    = tree.get(arg_node).span.range.begin;
        auto classify = [&](cfg::Predicate   kind,
                            std::string_view text) -> pg::Evidence
        {
            std::string s(text);
            auto        found = lookup(scope, s, point);
            if (found.status != Status::Valid || found.symbols.empty())
            {
                if (kind == cfg::Predicate::ValueName)
                {
                    return pg::Evidence::Proven;
                }
                if (kind == cfg::Predicate::TypeName
                    || kind == cfg::Predicate::TemplateName
                    || kind == cfg::Predicate::TypeTemplateName
                    || kind == cfg::Predicate::NamespaceName
                    || kind == cfg::Predicate::ConceptName)
                {
                    return pg::Evidence::Refuted;
                }
                return pg::Evidence::Unknown;
            }
            auto nk    = scopes_.get(found.symbols.front()).kind;
            bool is_ft = std::ranges::all_of(
                found.symbols,
                [&](auto id)
                {
                    auto& d = scopes_.get(id);
                    return d.kind == NameKind::Function
                           || (d.kind == NameKind::Template
                               && d.function_template);
                }
            );
            bool val = false;
            switch (kind)
            {
                case cfg::Predicate::TypeName:
                    val = (nk == NameKind::Type);
                    break;
                case cfg::Predicate::TemplateName:
                    val = (nk == NameKind::Template || nk == NameKind::Concept);
                    break;
                case cfg::Predicate::TypeTemplateName:
                    val = (nk == NameKind::Template && !is_ft);
                    break;
                case cfg::Predicate::NamespaceName:
                    val = (nk == NameKind::Namespace);
                    break;
                case cfg::Predicate::ScopeName:
                    val = (nk == NameKind::Namespace || nk == NameKind::Type);
                    break;
                case cfg::Predicate::ConceptName:
                    val = (nk == NameKind::Concept);
                    break;
                case cfg::Predicate::ValueName:
                    val =
                        (nk == NameKind::Variable || nk == NameKind::Function
                         || nk == NameKind::Enumerator || is_ft);
                    break;
                default:
                    return pg::Evidence::Unknown;
            }
            return val ? pg::Evidence::Proven : pg::Evidence::Refuted;
        };
        fmt_out = std::move(rewritten);

        struct LookupPointGuard
        {
            Session&                  s;
            std::optional<ByteOffset> old;

            ~LookupPointGuard()
            {
                s.lookup_point_override_ = old;
            }
        } lp_guard{*this, lookup_point_override_};

        lookup_point_override_ = point;
        SuppressPublish sp_interp(*this);
        for (auto& esrc : exprs)
        {
            auto snippet_graph =
                std::make_shared<st::CompilationGraph>(graph_->profile());
            auto parsed =
                pg::parse_expression_snippet(snippet_graph, esrc, classify);
            if (!parsed)
            {
                fail(
                    Error::Unsupported,
                    "failed to parse interpolated string expression"
                );
            }
            Tree sub_tree(*snippet_graph, parsed->first, opt_.max_region_nodes);
            extra_vals.push_back(
                expression(sub_tree, parsed->second, scope, b)
            );
        }
        return true;
    }

    std::optional<Session::EvalExpr> Session::invoke_format_string(
        std::string_view      fmt_str,
        std::vector<EvalExpr> extra_vals,
        ScopeId               scope,
        Builder&              b,
        ByteOffset            point
    )
    {
        std::array<std::string, 2> const std_fmt{"std", "format"};
        auto r = qualified_lookup(scope, std_fmt, point, true);
        if (r.status != Status::Valid || r.symbols.empty())
        {
            return std::nullopt;
        }
        auto elem = types_.qualify(types_.builtin(Builtin::Char), CV::Const);
        auto arr  = types_.array(elem, fmt_str.size() + 1);
        std::vector<EvalExpr> values;
        values.push_back(
            {{arr, Category::LValue}, static_string(b, Builtin::Char, fmt_str)}
        );
        for (auto& ev : extra_vals)
        {
            values.push_back(ev);
        }
        std::vector<Expr> args;
        for (auto& v : values)
        {
            args.push_back(v.expr);
        }
        SymbolId id{};
        for (auto sym : r.symbols)
        {
            if (ast_function_templates_.contains(sym)
                || function_templates_.contains(sym))
            {
                try
                {
                    id = instantiate_function(sym, args, {});
                    break;
                }
                catch (Failure const&)
                {}
            }
        }
        if (!id)
        {
            return std::nullopt;
        }
        auto&                      f = types_.get(scopes_.get(id).type);
        std::vector<std::uint32_t> call_args;
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            auto param = f.parameters[i];
            if (types_.get(param).kind == TypeKind::Record)
            {
                auto c = conversion_sequence(values[i].expr, param);
                require(c.status, Error::Conversion);
                auto rid =
                    c.rank == ConversionRank::UserDefined
                        ? materialize_converting_record(b, values[i], param)
                        : record_source(b, values[i], param);
                call_args.push_back(b.objects.at(rid).address);
            }
            else
            {
                call_args.push_back(converted(b, values[i], param));
            }
        }
        bool has_sret = !types_.reference(f.element)
                        && types_.get(f.element).kind == TypeKind::Record;
        std::uint32_t sret_obj = vm::invalid;
        if (has_sret)
        {
            sret_obj = temporary_object(b, f.element);
            call_args.push_back(b.objects.at(sret_obj).address);
        }
        auto dst = hidden_call(b, function_ids_.at(id), call_args);
        if (has_sret)
        {
            arm_destructor(b, sret_obj);
            b.temporaries.push_back(sret_obj);
            auto res = object_expr(b, sret_obj, f.element, Category::PRValue);
            res.temporary_root = sret_obj;
            return res;
        }
        return EvalExpr{{f.element}, dst};
    }

    Session::EvalExpr Session::call(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto k = tree.kids(n);
        if (k.size() < 3)
        {
            fail(Error::Conflict, "call shape");
        }
        auto name                 = k.front();
        auto collect_member_tmpls = [&](TypeId rec_t, std::string const& nm)
            -> std::vector<std::pair<TypeId, SymbolId>>
        {
            std::vector<std::pair<TypeId, SymbolId>> out;
            std::set<SymbolId>                       seen;
            auto visit = [&](auto&& self, TypeId ct) -> void
            {
                auto ut  = types_.unqualify(types_.remove_reference(ct));
                auto ent = types_.get(ut).entity;
                if (auto nit = nominal_scopes_.find(ent);
                    nit != nominal_scopes_.end())
                {
                    for (auto sym : scopes_.existing(nit->second, nm))
                    {
                        if (ast_function_templates_.contains(sym)
                            && seen.insert(sym).second)
                        {
                            out.emplace_back(ut, sym);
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
            visit(visit, rec_t);
            return out;
        };
        auto is_callable_record = [&](TypeId t) -> bool
        {
            auto u = types_.unqualify(types_.remove_reference(t));
            if (!types_.record(u))
            {
                return false;
            }
            return closure_types_.contains(types_.get(u).entity)
                   || has_method(u, "operator()")
                   || !collect_member_tmpls(u, "operator()").empty();
        };
        auto collect_call_args = [&](std::vector<EvalExpr>&      vals,
                                     std::vector<std::uint32_t>& ends,
                                     std::vector<std::size_t>&   temp_ends)
        {
            if (auto list = tree.direct(n, "expression-list"))
            {
                if (auto args = tree.direct(list, "initializer-list"))
                {
                    for (auto [a, expand] : argument_items(
                             tree,
                             args,
                             "initializer-list",
                             "initializer-clause"
                         ))
                    {
                        if (expand)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, a, scope, b))
                            {
                                vals.push_back(std::move(ev));
                                ends.push_back(b.pc());
                                temp_ends.push_back(b.temporaries.size());
                            }
                            continue;
                        }
                        vals.push_back(expression(tree, a, scope, b));
                        ends.push_back(b.pc());
                        temp_ends.push_back(b.temporaries.size());
                    }
                }
            }
        };
        auto pick_member_or_template_set =
            [&](Expr                                            receiver_expr,
                MethodSet const&                                mset,
                std::vector<std::pair<TypeId, SymbolId>> const& mt_syms,
                std::span<Expr const>                           call_exprs,
                std::span<templates::Argument const>            mt_explicit,
                bool                                            mt_has_explicit,
                MethodSet&                                      out_set,
                std::string& last_fail) -> bool
        {
            if (!mt_has_explicit && !mset.methods.empty())
            {
                std::vector<Expr> margs{receiver_expr};
                margs.insert(margs.end(), call_exprs.begin(), call_exprs.end());
                std::vector<Candidate> mcands;
                for (std::size_t i = 0; i < mset.methods.size(); ++i)
                {
                    auto& mm = *mset.methods[i];
                    if (mm.from_template)
                    {
                        continue;
                    }
                    if (mm.ref == '&'
                        && receiver_expr.category != Category::LValue
                        && !contains(mm.cv, CV::Const))
                    {
                        continue;
                    }
                    if (mm.ref == 'r'
                        && receiver_expr.category == Category::LValue)
                    {
                        continue;
                    }
                    auto params = types_.get(mm.declaration.type).parameters;
                    params.insert(
                        params.begin(),
                        method_object_parameter(
                            mm,
                            mset.owner,
                            receiver_expr.category
                        )
                    );
                    std::size_t dcnt = 0;
                    if (auto dit = method_default_exprs_.find(mm.function);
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
                if (overload_with(
                        types_,
                        mcands,
                        margs,
                        [&](Expr e, TypeId to)
                        {
                            return conversion_sequence(e, to);
                        }
                    ).status
                    == Status::Valid)
                {
                    out_set = mset;
                    return true;
                }
            }
            struct ResetProbe
            {
                Session&                       s;
                std::size_t                    saved;
                std::optional<SuppressPublish> sp;
                explicit ResetProbe(Session& x)
                    : s(x)
                    , saved(x.probe_depth_)
                {
                    if (saved && !x.suppress_publish_depth_)
                    {
                        sp.emplace(x);
                    }
                    s.probe_depth_ = 0;
                }
                ~ResetProbe()
                {
                    s.probe_depth_ = saved;
                }
            } reset_probe{*this};
            std::vector<std::pair<TypeId, std::size_t>> inst_indices;
            for (auto [owner_t, tsym] : mt_syms)
            {
                try
                {
                    if (auto midx = instantiate_member_template(
                            owner_t,
                            tsym,
                            call_exprs,
                            mt_explicit
                        ))
                    {
                        inst_indices.emplace_back(owner_t, *midx);
                    }
                }
                catch (Failure const& f)
                {
                    if (last_fail.empty())
                    {
                        last_fail = f.what();
                    }
                }
            }
            if (!inst_indices.empty())
            {
                auto chosen_owner = inst_indices.front().first;
                out_set =
                    {chosen_owner, {}, mset.accessible, false, mset.qualified};
                auto  ent  = types_.get(chosen_owner).entity;
                auto& rvec = record_methods_.at(ent);
                for (auto [owner_t, idx] : inst_indices)
                {
                    if (owner_t == chosen_owner)
                    {
                        out_set.methods.push_back(&rvec.at(idx));
                    }
                }
                return true;
            }
            return false;
        };
        if (probe_depth_)
        {
            // Speculative constraint probe: check member calls without side
            // effects or instantiation.
            auto pmember =
                tree.collect(name, "class-member-access-expression", 2);
            if (pmember.size() == 1
                && tree.get(pmember.front()).span.range
                       == tree.get(name).span.range)
            {
                auto mk = tree.kids(pmember.front());
                if (mk.size() != 3)
                {
                    fail(Error::Type, "member access shape");
                }
                auto mname = mk.back();
                auto mtoks = tree.tokens(mname, 8);
                auto obj   = expression(tree, mk[0], scope, b);
                auto mop   = tree.single_spelling(mk[1]);
                if (!mtoks.empty()
                    && tree.get(mtoks.front()).token == Token::BitwiseNot)
                {
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                TypeId   rty  = obj.expr.type;
                Category rcat = obj.expr.category;
                if (mop == "->")
                {
                    auto pt = decay(types_, rty);
                    if (types_.get(pt).kind != TypeKind::Pointer
                        || !types_.record(types_.get(pt).element))
                    {
                        fail(Error::Type, "arrow requires record pointer");
                    }
                    rty  = types_.get(pt).element;
                    rcat = Category::LValue;
                }
                else if (mop != "." || !types_.record(rty))
                {
                    fail(Error::Type, "member call requires record object");
                }
                auto mset = qualified_method_set(tree, mname, scope, rty);
                if (mset.methods.empty())
                {
                    fail(
                        Error::NoCandidate,
                        "unknown member function in requires probe"
                    );
                }
                std::vector<Expr> margs{{rty, rcat}};
                if (auto list = tree.direct(n, "expression-list"))
                {
                    if (auto args = tree.direct(list, "initializer-list"))
                    {
                        for (auto [a, expand] : argument_items(
                                 tree,
                                 args,
                                 "initializer-list",
                                 "initializer-clause"
                             ))
                        {
                            if (expand)
                            {
                                fail(
                                    Error::Unsupported,
                                    "pack expansion in requires probe"
                                );
                            }
                            margs.push_back(expression(tree, a, scope, b).expr);
                        }
                    }
                }
                std::vector<Candidate> cands;
                for (std::size_t i = 0; i < mset.methods.size(); ++i)
                {
                    auto& mm = *mset.methods[i];
                    if (mm.ref == '&' && rcat != Category::LValue
                        && !contains(mm.cv, CV::Const))
                    {
                        continue;
                    }
                    if (mm.ref == 'r' && rcat == Category::LValue)
                    {
                        continue;
                    }
                    auto params = types_.get(mm.declaration.type).parameters;
                    params.insert(
                        params.begin(),
                        method_object_parameter(mm, mset.owner, rcat)
                    );
                    std::size_t dcnt = 0;
                    if (auto dit = method_default_exprs_.find(mm.function);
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
                    cands.push_back(
                        {.id          = i + 1,
                         .parameters  = std::move(params),
                         .constraints = Status::Valid,
                         .variadic    = false,
                         .defaults    = dcnt}
                    );
                }
                auto sel = overload_with(
                    types_,
                    cands,
                    margs,
                    [&](Expr e, TypeId to)
                    {
                        return conversion_sequence(e, to);
                    }
                );
                require(sel.status, sel.error);
                auto& mm = *mset.methods.at(sel.candidate - 1);
                if (mm.deleted)
                {
                    fail(Error::Deleted, "deleted method in requires probe");
                }
                b.may_throw |= !types_.get(mm.declaration.type).noexcept_;
                auto probe_ret = [&](TypeId ret) -> EvalExpr
                {
                    auto base = types_.remove_reference(ret);
                    auto cat =
                        types_.reference(ret)
                            ? (types_.get(ret).kind == TypeKind::LReference
                                   ? Category::LValue
                                   : Category::XValue)
                            : Category::PRValue;
                    if (types_.is_void(base))
                    {
                        return {{base, Category::PRValue}, vm::invalid};
                    }
                    auto ub = types_.unqualify(base);
                    if (types_.record(ub)
                        || types_.get(ub).kind == TypeKind::Record)
                    {
                        (void)ensure_complete_record(ub);
                        if (types_.record(ub))
                        {
                            auto obj = allocate_object(b, ub);
                            return object_expr(b, obj, base, cat);
                        }
                        return {
                            {base, cat},
                            b.trap(),
                            {},
                            cat == Category::LValue ? b.reg() : vm::invalid
                        };
                    }
                    return EvalExpr{
                        {base, cat},
                        cat == Category::LValue ? vm::invalid : b.trap(),
                        {},
                        cat == Category::LValue ? b.reg() : vm::invalid
                    };
                };
                return probe_ret(types_.get(mm.declaration.type).element);
            }
            {
                auto probe_ret = [&](TypeId ret) -> EvalExpr
                {
                    auto base = types_.remove_reference(ret);
                    auto cat =
                        types_.reference(ret)
                            ? (types_.get(ret).kind == TypeKind::LReference
                                   ? Category::LValue
                                   : Category::XValue)
                            : Category::PRValue;
                    if (types_.is_void(base))
                    {
                        return {{base, Category::PRValue}, vm::invalid};
                    }
                    auto ub = types_.unqualify(base);
                    if (types_.record(ub)
                        || types_.get(ub).kind == TypeKind::Record)
                    {
                        (void)ensure_complete_record(ub);
                        if (types_.record(ub))
                        {
                            auto obj = allocate_object(b, ub);
                            return object_expr(b, obj, base, cat);
                        }
                        return {
                            {base, cat},
                            b.trap(),
                            {},
                            cat == Category::LValue ? b.reg() : vm::invalid
                        };
                    }
                    return EvalExpr{
                        {base, cat},
                        cat == Category::LValue ? vm::invalid : b.trap(),
                        {},
                        cat == Category::LValue ? b.reg() : vm::invalid
                    };
                };
                // Fast path for pre-registered, read-only native std.meta
                // queries.
                auto        tokens = tree.tokens(name, 256);
                std::size_t first  = !tokens.empty()
                                             && tree.get(tokens.front()).token
                                                    == Token::ScopeResolution
                                         ? 1
                                         : 0;
                bool        plain =
                    tokens.size() > first && ((tokens.size() - first) % 2 == 1);
                for (std::size_t i = first; plain && i < tokens.size(); ++i)
                {
                    plain = tree.get(tokens[i]).token
                            == ((i - first) % 2 ? Token::ScopeResolution
                                                : Token::Identifier);
                }
                if (plain && !native_meta_functions_.empty())
                {
                    auto mfound = lookup_syntax(tree, name, scope);
                    if (mfound.status == Status::Valid
                        && mfound.symbols.size() == 1
                        && native_meta_functions_.contains(
                            mfound.symbols.front()
                        ))
                    {
                        auto q =
                            native_meta_functions_.at(mfound.symbols.front());
                        auto list = tree.direct(n, "expression-list");
                        if (!list)
                        {
                            fail(Error::Type, "std.meta query arity");
                        }
                        auto init = tree.direct(list, "initializer-list");
                        if (!init)
                        {
                            fail(Error::Type, "std.meta query arity");
                        }
                        auto args = argument_items(
                            tree,
                            init,
                            "initializer-list",
                            "initializer-clause"
                        );
                        if (args.size() != 1 || args.front().second)
                        {
                            fail(Error::Type, "std.meta query arity");
                        }
                        auto x = expression(tree, args.front().first, scope, b);
                        auto reg = meta_reg(b, x);
                        auto dst = b.reg();
                        b.emit(
                            {.op  = vm::Op::MetaQuery,
                             .dst = dst,
                             .a   = reg,
                             .aux = unsigned(q)}
                        );
                        return {
                            {vm::meta_result(q) ? types_.meta_info()
                             : vm::meta_size_result(q)
                                 ? size_type()
                                 : types_.builtin(Builtin::Bool)},
                            dst
                        };
                    }
                }
                auto core = name;
                for (std::size_t i = 0; i < opt_.depth; ++i)
                {
                    auto sym  = tree.get(core).symbol;
                    auto kids = tree.kids(core);
                    if (transparent_expression(sym) && kids.size() == 1)
                    {
                        core = kids.front();
                    }
                    else if (
                        sym == "primary-expression" && kids.size() == 3
                        && tree.spelling(kids.front()) == "("
                        && tree.spelling(kids.back()) == ")"
                    )
                    {
                        core = kids[1];
                    }
                    else
                    {
                        break;
                    }
                }
                auto cname = tree.get(core).symbol;
                if (cname == "id-expression" || cname == "unqualified-id"
                    || cname == "qualified-id" || cname == "simple-template-id"
                    || cname == "Token")
                {
                    std::vector<templates::Argument> explicit_args;
                    NodeId                           outer_sid{};
                    {
                        auto sids = tree.collect(
                            core,
                            "simple-template-id",
                            opt_.max_region_nodes
                        );
                        if (!sids.empty())
                        {
                            outer_sid = sids.front();
                            for (auto c : sids)
                            {
                                if (tree.get(c).span.range.length
                                    > tree.get(outer_sid).span.range.length)
                                {
                                    outer_sid = c;
                                }
                            }
                            auto ctoks   = tree.tokens(core, 256);
                            auto sid_end = tree.get(outer_sid).span.range.end();
                            if (!std::ranges::any_of(
                                    ctoks,
                                    [&](auto tk)
                                    {
                                        return tree.get(tk).span.range.begin
                                                   >= sid_end
                                               && (tree.get(tk).token
                                                       == Token::ScopeResolution
                                                   || tree.get(tk).token
                                                          == Token::Identifier);
                                    }
                                ))
                            {
                                explicit_args = explicit_template_arguments(
                                    tree,
                                    outer_sid,
                                    scope
                                );
                            }
                            else
                            {
                                outer_sid = {};
                            }
                        }
                    }
                    std::vector<Expr> margs;
                    if (auto list = tree.direct(n, "expression-list"))
                    {
                        if (auto args = tree.direct(list, "initializer-list"))
                        {
                            for (auto [a, expand] : argument_items(
                                     tree,
                                     args,
                                     "initializer-list",
                                     "initializer-clause"
                                 ))
                            {
                                if (expand)
                                {
                                    for (auto& ev : expand_pack_argument(
                                             tree,
                                             a,
                                             scope,
                                             b
                                         ))
                                    {
                                        margs.push_back(ev.expr);
                                    }
                                }
                                else
                                {
                                    margs.push_back(
                                        expression(tree, a, scope, b).expr
                                    );
                                }
                            }
                        }
                    }
                    auto lk = lookup_syntax(tree, core, scope);
                    if (lk.status == Status::Valid && lk.symbols.size() == 1
                        && scopes_.get(lk.symbols.front()).kind
                               == NameKind::Variable)
                    {
                        auto  sym = lk.symbols.front();
                        auto& sd  = scopes_.get(sym);
                        auto  udt =
                            types_.unqualify(types_.remove_reference(sd.type));
                        if (types_.record(udt)
                            && (has_method(udt, "operator()")
                                || !collect_member_tmpls(udt, "operator()")
                                        .empty()))
                        {
                            auto obj  = expression(tree, name, scope, b);
                            auto mset = method_set(obj.expr.type, "operator()");
                            auto op_tmpls =
                                collect_member_tmpls(udt, "operator()");
                            MethodSet probe_set;
                            if (op_tmpls.empty())
                            {
                                probe_set = mset;
                            }
                            else
                            {
                                std::string last_fail;
                                if (!pick_member_or_template_set(
                                        obj.expr,
                                        mset,
                                        op_tmpls,
                                        margs,
                                        {},
                                        false,
                                        probe_set,
                                        last_fail
                                    ))
                                {
                                    if (!mset.methods.empty())
                                    {
                                        probe_set = mset;
                                    }
                                    else
                                    {
                                        fail(
                                            Error::NoCandidate,
                                            last_fail.empty()
                                                ? "no matching operator() in "
                                                  "requires probe"
                                                : last_fail.c_str()
                                        );
                                    }
                                }
                            }
                            std::vector<Expr> omargs{obj.expr};
                            for (auto& e : margs)
                            {
                                omargs.push_back(e);
                            }
                            std::vector<Candidate> cands;
                            for (std::size_t i = 0;
                                 i < probe_set.methods.size();
                                 ++i)
                            {
                                auto& mm = *probe_set.methods[i];
                                if (mm.ref == '&'
                                    && obj.expr.category != Category::LValue
                                    && !contains(mm.cv, CV::Const))
                                {
                                    continue;
                                }
                                if (mm.ref == 'r'
                                    && obj.expr.category == Category::LValue)
                                {
                                    continue;
                                }
                                auto params =
                                    types_.get(mm.declaration.type).parameters;
                                params.insert(
                                    params.begin(),
                                    method_object_parameter(
                                        mm,
                                        probe_set.owner,
                                        obj.expr.category
                                    )
                                );
                                std::size_t dcnt = 0;
                                if (auto dit =
                                        method_default_exprs_.find(mm.function);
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
                                cands.push_back(
                                    {.id          = i + 1,
                                     .parameters  = std::move(params),
                                     .constraints = Status::Valid,
                                     .variadic    = false,
                                     .templated   = mm.from_template,
                                     .defaults    = dcnt}
                                );
                            }
                            auto sel = overload_with(
                                types_,
                                cands,
                                omargs,
                                [&](Expr e, TypeId to)
                                {
                                    return conversion_sequence(e, to);
                                }
                            );
                            require(sel.status, sel.error);
                            auto& mm = *probe_set.methods.at(sel.candidate - 1);
                            if (mm.deleted)
                            {
                                fail(
                                    Error::Deleted,
                                    "deleted operator() in requires probe"
                                );
                            }
                            b.may_throw |=
                                !types_.get(mm.declaration.type).noexcept_;
                            return probe_ret(
                                types_.get(mm.declaration.type).element
                            );
                        }
                        auto vpt = decay(types_, sd.type);
                        if (types_.get(vpt).kind == TypeKind::Pointer
                            && types_.get(types_.get(vpt).element).kind
                                   == TypeKind::Function)
                        {
                            auto& ft = types_.get(types_.get(vpt).element);
                            if ((!ft.variadic
                                 && margs.size() != ft.parameters.size())
                                || (ft.variadic
                                    && margs.size() < ft.parameters.size()))
                            {
                                fail(
                                    Error::Type,
                                    "indirect call arity mismatch in requires "
                                    "probe"
                                );
                            }
                            for (std::size_t i = 0; i < ft.parameters.size();
                                 ++i)
                            {
                                auto c = conversion_sequence(
                                    margs[i],
                                    ft.parameters[i]
                                );
                                require(c.status, Error::Conversion);
                            }
                            b.may_throw |= !ft.noexcept_;
                            return probe_ret(ft.element);
                        }
                    }
                    if (tree.collect(core, "nested-name-specifier", 2).empty()
                        && cname != "qualified-id")
                    {
                        NodeId ftok =
                            outer_sid
                                ? tree.simple_identifier(
                                      tree.direct(outer_sid, "template-name")
                                  )
                                : tree.simple_identifier(core);
                        if (ftok)
                        {
                            augment_adl(
                                lk,
                                tree.identifier(ftok),
                                tree.get(ftok).span.range.begin,
                                margs
                            );
                        }
                    }
                    if (lk.status != Status::Valid)
                    {
                        require(lk.status, Error::NoCandidate);
                    }
                    std::vector<SymbolId> fsyms, tsums;
                    std::set<SymbolId>    seen;
                    for (auto sym : lk.symbols)
                    {
                        if (auto pit = instance_primaries_.find(sym);
                            pit != instance_primaries_.end())
                        {
                            sym = pit->second;
                        }
                        if (!seen.insert(sym).second)
                        {
                            continue;
                        }
                        if (ast_function_templates_.contains(sym)
                            || function_templates_.contains(sym))
                        {
                            tsums.push_back(sym);
                        }
                        else if (scopes_.get(sym).kind == NameKind::Function)
                        {
                            fsyms.push_back(sym);
                        }
                    }
                    std::vector<Candidate> cands;
                    std::vector<SymbolId>  resolved;
                    if (explicit_args.empty())
                    {
                        for (auto fsym : fsyms)
                        {
                            auto& x   = scopes_.get(fsym);
                            auto& t   = types_.get(x.type);
                            auto  df  = function_defaults_.find(fsym);
                            auto  dfe = function_default_exprs_.find(fsym);
                            std::size_t count = 0;
                            if (dfe != function_default_exprs_.end())
                            {
                                count = std::size_t(
                                    std::ranges::count_if(
                                        dfe->second,
                                        [](auto const& p)
                                        {
                                            return bool(p.first);
                                        }
                                    )
                                );
                            }
                            else if (df != function_defaults_.end())
                            {
                                count = std::size_t(
                                    std::ranges::count_if(
                                        df->second,
                                        [](auto const& y)
                                        {
                                            return bool(y);
                                        }
                                    )
                                );
                            }
                            resolved.push_back(fsym);
                            cands.push_back(
                                {.id          = resolved.size(),
                                 .parameters  = t.parameters,
                                 .constraints = Status::Valid,
                                 .variadic    = t.variadic,
                                 .templated   = false,
                                 .defaults    = count}
                            );
                        }
                    }
                    for (auto tsym : tsums)
                    {
                        auto saved_trace = last_unwind_trace_;
                        try
                        {
                            auto inst = instantiate_function(
                                tsym,
                                margs,
                                explicit_args
                            );
                            auto& t = types_.get(scopes_.get(inst).type);
                            resolved.push_back(inst);
                            cands.push_back(
                                {.id          = resolved.size(),
                                 .parameters  = t.parameters,
                                 .constraints = Status::Valid,
                                 .variadic    = t.variadic,
                                 .templated   = true,
                                 .defaults    = 0}
                            );
                        }
                        catch (Failure const&)
                        {
                            last_unwind_trace_ = std::move(saved_trace);
                        }
                    }
                    auto sel = overload_with(
                        types_,
                        cands,
                        margs,
                        [&](Expr e, TypeId to)
                        {
                            return conversion_sequence(e, to);
                        }
                    );
                    require(sel.status, sel.error);
                    auto chosen = resolved.at(sel.candidate - 1);
                    if (deleted_functions_.contains(chosen))
                    {
                        fail(
                            Error::Deleted,
                            "call to deleted function in requires probe"
                        );
                    }
                    auto& sig = types_.get(scopes_.get(chosen).type);
                    b.may_throw |= !sig.noexcept_;
                    return probe_ret(sig.element);
                }
            }
            fail(
                Error::Unsupported,
                "function calls in speculative constraints need transactional "
                "Sema"
            );
        }
        auto eval_indirect = [&](EvalExpr callee) -> EvalExpr
        {
            auto uct =
                types_.unqualify(types_.remove_reference(callee.expr.type));
            if (types_.record(uct)
                && closure_types_.contains(types_.get(uct).entity))
            {
                return invoke_closure(tree, n, callee, scope, b);
            }
            if (types_.record(uct))
            {
                auto op_tmpls = collect_member_tmpls(uct, "operator()");
                if (has_method(callee.expr.type, "operator()")
                    || !op_tmpls.empty())
                {
                    auto mset = method_set(callee.expr.type, "operator()");
                    if (op_tmpls.empty())
                    {
                        return method_call_args(
                            tree,
                            n,
                            scope,
                            b,
                            callee,
                            mset
                        );
                    }
                    std::vector<EvalExpr>      mvals;
                    std::vector<std::uint32_t> mends;
                    std::vector<std::size_t>   mtemp_ends;
                    collect_call_args(mvals, mends, mtemp_ends);
                    std::vector<Expr> call_exprs;
                    call_exprs.reserve(mvals.size());
                    for (auto& v : mvals)
                    {
                        call_exprs.push_back(v.expr);
                    }
                    MethodSet   resolved_set;
                    std::string last_fail;
                    if (pick_member_or_template_set(
                            callee.expr,
                            mset,
                            op_tmpls,
                            call_exprs,
                            {},
                            false,
                            resolved_set,
                            last_fail
                        ))
                    {
                        return invoke_method(
                            b,
                            callee,
                            resolved_set,
                            mvals,
                            mends,
                            mtemp_ends
                        );
                    }
                    if (!mset.methods.empty())
                    {
                        return invoke_method(
                            b,
                            callee,
                            mset,
                            mvals,
                            mends,
                            mtemp_ends
                        );
                    }
                    fail(
                        Error::NoCandidate,
                        last_fail.empty()
                            ? "no matching operator() for callable object"
                            : last_fail.c_str()
                    );
                }
            }
            auto  pt_id = decay(types_, callee.expr.type);
            auto& pt    = types_.get(pt_id);
            if (pt.kind != TypeKind::Pointer
                || types_.get(pt.element).kind != TypeKind::Function)
            {
                fail(
                    Error::Type,
                    "called expression is not a function or function pointer"
                );
            }
            auto  fn_type_id = pt.element;
            auto& f          = types_.get(fn_type_id);
            auto  callee_reg = b.reg();
            b.move(callee_reg, value_reg(b, callee));
            std::vector<EvalExpr>      values;
            std::vector<std::uint32_t> argument_ends;
            std::vector<std::size_t>   temporary_ends;
            auto                       append = [&](EvalExpr v)
            {
                if (values.size() >= opt_.templates.arguments)
                {
                    fail(Error::Budget, "expanded call argument budget");
                }
                values.push_back(v);
                argument_ends.push_back(b.pc());
                temporary_ends.push_back(b.temporaries.size());
            };
            auto list = tree.direct(n, "expression-list");
            if (list)
            {
                auto args = tree.direct(list, "initializer-list");
                if (!args)
                {
                    fail(Error::Conflict, "missing call initializer-list");
                }
                for (auto [a, expand] : argument_items(
                         tree,
                         args,
                         "initializer-list",
                         "initializer-clause"
                     ))
                {
                    if (expand)
                    {
                        fail(
                            Error::Unsupported,
                            "indirect call pack expansion"
                        );
                    }
                    append(expression(tree, a, scope, b));
                }
            }
            if ((!f.variadic && values.size() != f.parameters.size())
                || (f.variadic && values.size() < f.parameters.size()))
            {
                fail(Error::Type, "indirect call arity mismatch");
            }
            std::vector<std::uint32_t> converted_args;
            std::vector<std::uint32_t> copies;
            std::uint32_t              shift           = 0;
            std::size_t                temporary_shift = 0;
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                auto          begin      = b.pc();
                auto          temp_begin = b.temporaries.size();
                auto          param = i < f.parameters.size()
                                          ? f.parameters[i]
                                          : decay(types_, values[i].expr.type);
                auto&         x     = values[i];
                std::uint32_t reg;
                if (types_.get(param).kind == TypeKind::Record)
                {
                    auto c = conversion_sequence(x.expr, param);
                    require(c.status, Error::Conversion);
                    require_trivial_parameter(param);
                    auto id = c.rank == ConversionRank::UserDefined
                                  ? materialize_converting_record(b, x, param)
                                  : record_source(b, x, param);
                    if (id == vm::invalid)
                    {
                        fail(
                            Error::Unsupported,
                            "by-value record requires addressable source"
                        );
                    }
                    if (i + 1 < values.size())
                    {
                        auto copy = temporary_object(b, param);
                        copy_object(b, copy, id);
                        copies.push_back(copy);
                        id = copy;
                    }
                    reg = b.objects.at(id).address;
                }
                else
                {
                    reg = converted(b, x, param);
                }
                auto saved = b.reg();
                b.move(saved, reg);
                converted_args.push_back(saved);
                auto count = b.pc() - begin;
                b.relocate_tail(begin, argument_ends[i] + shift);
                shift += count;
                auto temp_count = b.temporaries.size() - temp_begin;
                auto temp_at    = temporary_ends[i] + temporary_shift;
                if (temp_at > temp_begin)
                {
                    fail(Error::Conflict, "invalid temporary ordering");
                }
                std::rotate(
                    b.temporaries.begin() + temp_at,
                    b.temporaries.begin() + temp_begin,
                    b.temporaries.end()
                );
                temporary_shift += temp_count;
            }
            auto base = b.reg();
            if (!converted_args.empty())
            {
                for (std::size_t i = 1; i < converted_args.size(); ++i)
                {
                    (void)b.reg();
                }
                for (std::size_t i = 0; i < converted_args.size(); ++i)
                {
                    b.move(base + std::uint32_t(i), converted_args[i]);
                }
            }
            auto dst = b.reg();
            b.emit(
                {.op        = vm::Op::CallIndirect,
                 .dst       = dst,
                 .a         = base,
                 .b         = callee_reg,
                 .aux       = std::uint32_t(converted_args.size()),
                 .immediate = fn_type_id.slot}
            );
            b.calls = true;
            b.may_throw |= !f.noexcept_;
            for (auto it = copies.rbegin(); it != copies.rend(); ++it)
            {
                destroy_projection(b, *it);
            }
            auto type = types_.remove_reference(f.element);
            auto category =
                types_.reference(f.element)
                    ? types_.get(f.element).kind == TypeKind::LReference
                          ? Category::LValue
                          : Category::XValue
                    : Category::PRValue;
            if (types_.reference(f.element))
            {
                if (types_.record(type))
                {
                    return object_expr(
                        b,
                        project_object(b, type, dst),
                        type,
                        category
                    );
                }
                return {{type, category}, vm::invalid, {}, dst};
            }
            return {{type, category}, dst};
        };
        auto core = name;
        for (std::size_t i = 0; i < opt_.depth; ++i)
        {
            auto sym = tree.get(core).symbol;
            if (sym == "lambda-expression")
            {
                return lambda_call(tree, core, n, scope, b);
            }
            auto kids = tree.kids(core);
            if (transparent_expression(sym) && kids.size() == 1)
            {
                core = kids.front();
            }
            else if (
                sym == "primary-expression" && kids.size() == 3
                && tree.spelling(kids.front()) == "("
                && tree.spelling(kids.back()) == ")"
            )
            {
                core = kids[1];
            }
            else
            {
                break;
            }
        }
        auto member = tree.collect(name, "class-member-access-expression", 2);
        if (member.size() == 1
            && tree.get(member.front()).span.range == tree.get(name).span.range)
        {
            auto mname = tree.kids(member.front()).back();
            auto mtoks = tree.tokens(mname, 8);
            if (!mtoks.empty()
                && tree.get(mtoks.front()).token == Token::BitwiseNot)
            {
                auto mk  = tree.kids(member.front());
                auto obj = expression(tree, mk[0], scope, b);
                auto mop = tree.single_spelling(mk[1]);
                auto scalar = [&](TypeId t)
                {
                    auto k = types_.get(t).kind;
                    return types_.arithmetic(t) || k == TypeKind::Pointer
                           || k == TypeKind::Enum || k == TypeKind::MemberPointer;
                };
                if (mop == "->")
                {
                    for (int hop = 0;
                         hop < 8 && types_.record(obj.expr.type)
                         && has_method(obj.expr.type, "operator->");
                         ++hop)
                    {
                        obj = invoke_method(
                            b,
                            obj,
                            method_set(obj.expr.type, "operator->"),
                            {}
                        );
                    }
                    auto& pt = types_.get(decay(types_, obj.expr.type));
                    if (pt.kind == TypeKind::Pointer
                        && types_.record(pt.element))
                    {
                        auto pid =
                            project_object(b, pt.element, value_reg(b, obj));
                        destroy_projection(b, pid);
                    }
                    else if (pt.kind == TypeKind::Pointer && scalar(pt.element))
                    {
                        b.emit({.op = vm::Op::EndLifetime, .a = value_reg(b, obj), .aux = 1});
                    }
                }
                else if (
                    types_.record(obj.expr.type) && obj.object != vm::invalid
                )
                {
                    destroy_projection(b, obj.object);
                }
                else if (obj.address != vm::invalid && scalar(obj.expr.type))
                {
                    b.emit({.op = vm::Op::EndLifetime, .a = obj.address, .aux = 1});
                }
                return {{types_.builtin(Builtin::Void)}, vm::invalid};
            }
            auto receiver = method_receiver(tree, member.front(), scope, b);
            auto msids    = tree.collect(
                mname,
                "simple-template-id",
                opt_.max_region_nodes
            );
            std::string                      mt_name;
            std::vector<templates::Argument> mt_explicit;
            bool                             mt_has_explicit = false;
            if (!msids.empty())
            {
                NodeId msid = msids.front();
                for (auto c : msids)
                {
                    if (tree.get(c).span.range.length
                        > tree.get(msid).span.range.length)
                    {
                        msid = c;
                    }
                }
                mt_name = tree.identifier(
                    tree.simple_identifier(tree.direct(msid, "template-name"))
                );
                mt_explicit = explicit_template_arguments(tree, msid, scope);
                mt_has_explicit = true;
            }
            else if (
                mtoks.size() == 1
                && tree.get(mtoks.front()).token == Token::Identifier
            )
            {
                mt_name = tree.identifier(mtoks.front());
            }
            auto mt_syms =
                mt_name.empty()
                    ? std::vector<std::pair<TypeId, SymbolId>>{}
                    : collect_member_tmpls(receiver.expr.type, mt_name);
            if (mt_has_explicit || !mt_syms.empty())
            {
                auto mset =
                    mt_has_explicit
                        ? MethodSet{types_.unqualify(receiver.expr.type)}
                        : qualified_method_set(
                              tree,
                              mname,
                              scope,
                              receiver.expr.type
                          );
                std::vector<EvalExpr>      mvals;
                std::vector<std::uint32_t> mends;
                std::vector<std::size_t>   mtemp_ends;
                collect_call_args(mvals, mends, mtemp_ends);
                std::vector<Expr> call_exprs;
                for (auto& v : mvals)
                {
                    call_exprs.push_back(v.expr);
                }
                MethodSet   tset;
                std::string last_fail;
                if (pick_member_or_template_set(
                        receiver.expr,
                        mset,
                        mt_syms,
                        call_exprs,
                        mt_explicit,
                        mt_has_explicit,
                        tset,
                        last_fail
                    ))
                {
                    return invoke_method(
                        b,
                        receiver,
                        tset,
                        mvals,
                        mends,
                        mtemp_ends
                    );
                }
                if (!mset.methods.empty() || !mset.data)
                {
                    return invoke_method(
                        b,
                        receiver,
                        mset,
                        mvals,
                        mends,
                        mtemp_ends
                    );
                }
            }
            auto mset =
                qualified_method_set(tree, mname, scope, receiver.expr.type);
            if (!mset.methods.empty() || !mset.data)
            {
                return method_call_args(tree, n, scope, b, receiver, mset);
            }
            auto tok = tree.simple_identifier(mname);
            auto mem = find_member(receiver.expr.type, tree.identifier(tok));
            if (!mem.member || !mem.accessible
                || receiver.object == vm::invalid)
            {
                fail(Error::Type, "inaccessible data member call");
            }
            auto ft = types_.qualify(
                mem.member->type,
                types_.get(receiver.expr.type).cv
            );
            auto mid = receiver.object;
            for (auto idx : mem.path)
            {
                mid = b.objects.at(mid).children.at(idx);
            }
            auto fval = object_expr(
                b,
                mid,
                ft,
                receiver.expr.category == Category::LValue ? Category::LValue
                                                           : Category::XValue
            );
            if (is_callable_record(fval.expr.type))
            {
                return eval_indirect(fval);
            }
            auto  pt_id = decay(types_, fval.expr.type);
            auto& pt    = types_.get(pt_id);
            if (pt.kind != TypeKind::Pointer
                || types_.get(pt.element).kind != TypeKind::Function)
            {
                fail(Error::Type, "data member is not callable");
            }
            return eval_indirect(fval);
        }
        auto simple = tree.tokens(name, 256);
        if (b.this_object != vm::invalid && simple.size() == 3
            && tree.get(simple[0]).token == Token::Identifier
            && tree.get(simple[1]).token == Token::ScopeResolution
            && tree.get(simple[2]).token == Token::Identifier)
        {
            auto found = lookup(
                scope,
                tree.identifier(simple[0]),
                tree.get(simple[0]).span.range.begin
            );
            if (found.status == Status::Valid && found.symbols.size() == 1
                && scopes_.get(found.symbols.front()).kind == NameKind::Type
                && types_.record(scopes_.get(found.symbols.front()).type))
            {
                auto target_cls = scopes_.get(found.symbols.front()).type;
                auto self_cls   = b.objects.at(b.this_object).type;
                if (base_path(types_, self_cls, target_cls).status
                        == Status::Valid
                    && !method_set(target_cls, tree.identifier(simple[2]))
                            .methods.empty())
                {
                    auto receiver = object_expr(b, b.this_object, self_cls);
                    return method_call_args(
                        tree,
                        n,
                        scope,
                        b,
                        receiver,
                        qualified_method_set(
                            tree,
                            name,
                            scope,
                            receiver.expr.type
                        )
                    );
                }
            }
        }
        if (simple.size() == 1
            && tree.get(simple.front()).token == Token::Identifier)
        {
            auto spelling = tree.identifier(simple.front());
            auto found    = lookup(
                scope,
                spelling,
                tree.get(simple.front()).span.range.begin
            );
            if (b.this_object != vm::invalid
                && !local_member_shadow(
                    b,
                    scope,
                    spelling,
                    tree.get(simple.front()).span.range.begin
                ))
            {
                auto self    = b.objects.at(b.this_object).type;
                auto set     = method_set(self, spelling);
                auto self_mt = collect_member_tmpls(self, spelling);
                if (!self_mt.empty())
                {
                    auto obj = object_expr(b, b.this_object, self);
                    std::vector<EvalExpr>      mvals;
                    std::vector<std::uint32_t> mends;
                    std::vector<std::size_t>   mtemp_ends;
                    collect_call_args(mvals, mends, mtemp_ends);
                    std::vector<Expr> call_exprs;
                    for (auto& v : mvals)
                    {
                        call_exprs.push_back(v.expr);
                    }
                    MethodSet   tset;
                    std::string last_fail;
                    if (pick_member_or_template_set(
                            obj.expr,
                            set,
                            self_mt,
                            call_exprs,
                            {},
                            false,
                            tset,
                            last_fail
                        ))
                    {
                        return invoke_method(
                            b,
                            obj,
                            tset,
                            mvals,
                            mends,
                            mtemp_ends
                        );
                    }
                    if (!set.methods.empty())
                    {
                        return invoke_method(
                            b,
                            obj,
                            set,
                            mvals,
                            mends,
                            mtemp_ends
                        );
                    }
                    if (!last_fail.empty())
                    {
                        fail(Error::NoCandidate, last_fail.c_str());
                    }
                }
                if (!set.methods.empty())
                {
                    auto obj = object_expr(b, b.this_object, self);
                    return method_call_args(tree, n, scope, b, obj, set);
                }
                if (set.data)
                {
                    auto  obj   = name_expression(tree, name, scope, b);
                    auto  pt_id = decay(types_, obj.expr.type);
                    auto& pt    = types_.get(pt_id);
                    if (is_callable_record(obj.expr.type)
                        || (pt.kind == TypeKind::Pointer
                            && types_.get(pt.element).kind
                                   == TypeKind::Function))
                    {
                        return eval_indirect(obj);
                    }
                    fail(Error::Type, "data member is not callable");
                }
            }
            if (found.status == Status::Valid && found.symbols.size() == 1
                && scopes_.get(found.symbols.front()).kind
                       == NameKind::Variable)
            {
                auto vt = scopes_.get(found.symbols.front()).type;
                if (is_callable_record(vt))
                {
                    return eval_indirect(name_expression(tree, name, scope, b));
                }
            }
        }
        if (tree.get(core).symbol == "pm-expression")
        {
            auto ck = tree.kids(core);
            if (ck.size() == 3
                && (tree.single_spelling(ck[1]) == ".*"
                    || tree.single_spelling(ck[1]) == "->*"))
            {
                auto obj = expression(tree, ck[0], scope, b);
                auto op  = tree.single_spelling(ck[1]);
                if (op == "->*")
                {
                    auto ptr = types_.get(obj.expr.type);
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
                if (!types_.record(obj.expr.type) || obj.object == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "member pointer requires addressable class object"
                    );
                }
                auto mp = expression(tree, ck[2], scope, b);
                if (types_.get(mp.expr.type).kind != TypeKind::MemberPointer)
                {
                    fail(
                        Error::Type,
                        "right operand of .* must be member pointer function"
                    );
                }
                auto mp_t = types_.get(mp.expr.type);
                if (types_.get(mp_t.element).kind != TypeKind::Function)
                {
                    fail(
                        Error::Type,
                        "called member pointer must denote member function"
                    );
                }
                std::vector<EvalExpr> values;
                auto                  list = tree.direct(n, "expression-list");
                if (list)
                {
                    auto args = tree.direct(list, "initializer-list");
                    if (!args)
                    {
                        fail(Error::Conflict, "missing call initializer-list");
                    }
                    for (auto [a, expand] : argument_items(
                             tree,
                             args,
                             "initializer-list",
                             "initializer-clause"
                         ))
                    {
                        if (expand)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, a, scope, b))
                            {
                                values.push_back(std::move(ev));
                            }
                        }
                        else
                        {
                            values.push_back(expression(tree, a, scope, b));
                        }
                    }
                }
                auto mp_reg     = value_reg(b, mp);
                auto invoke_mpt = [&](MemberPtrTarget const& mpt)
                {
                    auto rel = base_path(types_, obj.expr.type, mpt.owner);
                    require(rel.status, Error::Type);
                    if (!rel.accessible)
                    {
                        fail(
                            Error::Conversion,
                            "inaccessible member pointer base"
                        );
                    }
                    auto      full_set = method_set(mpt.owner, mpt.method_name);
                    MethodSet filtered{
                        full_set.owner,
                        {},
                        full_set.accessible,
                        full_set.data,
                        full_set.qualified
                    };
                    for (auto* mm : full_set.methods)
                    {
                        if (mm->syntax == mpt.syntax
                            || mm->declaration.type == mpt.field_type)
                        {
                            filtered.methods.push_back(mm);
                        }
                    }
                    if (filtered.methods.empty())
                    {
                        filtered = std::move(full_set);
                    }
                    return invoke_method(b, obj, filtered, values);
                };
                Builder pb   = b;
                auto    mpev = evaluate(std::move(pb), mp_reg);
                if (mpev.status == Status::Valid)
                {
                    auto* mpiv = std::get_if<Integer>(&mpev.value);
                    if (!mpiv || mpiv->bits == 0
                        || mpiv->bits > member_ptrs_.size())
                    {
                        fail(
                            Error::NonConstant,
                            "invalid or null member function pointer"
                        );
                    }
                    auto const& mpt = member_ptrs_[std::size_t(mpiv->bits - 1)];
                    if (!mpt.is_method)
                    {
                        fail(
                            Error::Type,
                            "member pointer is not a member function"
                        );
                    }
                    return invoke_mpt(mpt);
                }
                std::vector<std::size_t> matching;
                for (std::size_t idx = 0; idx < member_ptrs_.size(); ++idx)
                {
                    auto const& cand = member_ptrs_[idx];
                    if (!cand.is_method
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
                auto& sig          = types_.get(mp_t.element);
                bool  returns_void = types_.is_void(sig.element);
                bool  returns_record =
                    !types_.reference(sig.element)
                    && types_.get(sig.element).kind == TypeKind::Record;
                if (returns_record)
                {
                    fail(
                        Error::Unsupported,
                        "runtime member function pointer returning record not "
                        "supported"
                    );
                }
                auto res_reg = returns_void ? vm::invalid : b.reg();
                std::vector<std::uint32_t> done_jumps;
                for (auto idx : matching)
                {
                    auto test = b.binary(
                        vm::Op::Eq,
                        mp_reg,
                        b.integer(Integer::make({64, false, false}, idx + 1))
                    );
                    auto br      = b.emit({.op = vm::Op::Branch, .a = test});
                    b.code[br].b = b.pc();
                    auto rval    = invoke_mpt(member_ptrs_[idx]);
                    if (!returns_void)
                    {
                        auto rreg = types_.reference(sig.element)
                                        ? rval.address
                                        : value_reg(b, rval);
                        b.move(res_reg, rreg);
                    }
                    done_jumps.push_back(b.emit({.op = vm::Op::Jump}));
                    b.code[br].aux = b.pc();
                }
                b.emit({.op = vm::Op::NonConstant});
                for (auto j : done_jumps)
                {
                    b.code[j].aux = b.pc();
                }
                auto result = types_.remove_reference(sig.element);
                auto category =
                    types_.reference(sig.element)
                        ? types_.get(sig.element).kind == TypeKind::LReference
                              ? Category::LValue
                              : Category::XValue
                        : Category::PRValue;
                if (types_.reference(sig.element))
                {
                    if (types_.record(result))
                    {
                        return object_expr(
                            b,
                            project_object(b, result, res_reg),
                            result,
                            category
                        );
                    }
                    return {{result, category}, vm::invalid, {}, res_reg};
                }
                return {{result, category}, res_reg};
            }
        }
        if (tree.get(core).symbol != "id-expression"
            && tree.get(core).symbol != "unqualified-id"
            && tree.get(core).symbol != "Token"
            && tree.get(core).symbol != "splice-expression"
            && tree.get(core).symbol != "simple-template-id")
        {
            return eval_indirect(expression(tree, name, scope, b));
        }
        SymbolId spliced_function{};
        if (tree.get(core).symbol == "splice-expression")
        {
            auto part = tree.direct(core, "splice-specifier");
            if (!part || tree.kids(core).size() != 1)
            {
                fail(
                    Error::Unsupported,
                    "function template splice call requires specialization "
                    "support"
                );
            }
            auto reflected = splice(tree, part, scope);
            if (reflected.kind != ReflectKind::Entity || !reflected.symbol
                || scopes_.get(reflected.symbol).kind != NameKind::Function)
            {
                fail(Error::Type, "call splice requires a reflected function");
            }
            spliced_function = reflected.symbol;
            auto& decl       = scopes_.get(spliced_function);
            publish_type(core, decl.type);
            publish(
                core,
                ValueCategory,
                st::Value::u64(unsigned(Category::LValue))
            );
            publish(
                core,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
        }
        auto   explicit_id = spliced_function ? std::vector<NodeId>{}
                                              : tree.collect(
                                                    name,
                                                    "simple-template-id",
                                                    opt_.max_region_nodes
                                                );
        Lookup r;
        std::vector<templates::Argument> explicit_args;
        NodeId                           trailing_tid{};
        if (!explicit_id.empty())
        {
            NodeId id = explicit_id.front();
            for (auto c : explicit_id)
            {
                if (tree.get(c).span.range.length
                    > tree.get(id).span.range.length)
                {
                    id = c;
                }
            }
            if (tree.get(id).span.range.end()
                == tree.get(name).span.range.end())
            {
                trailing_tid = id;
            }
        }
        if (spliced_function)
        {
            r = {Status::Valid, {spliced_function}};
        }
        else if (trailing_tid)
        {
            auto token = tree.simple_identifier(
                tree.direct(trailing_tid, "template-name")
            );
            auto ts       = tree.tokens(name, 4096);
            auto id_range = tree.get(trailing_tid).span.range;
            std::vector<std::string> qnames;
            bool                     qabs = false;
            for (auto tok : ts)
            {
                auto span = tree.get(tok).span.range;
                if (span.end() > id_range.end())
                {
                    fail(
                        Error::Unsupported,
                        "complex qualified template-id call"
                    );
                }
                if (span.begin < id_range.begin)
                {
                    if (tree.get(tok).token == Token::ScopeResolution
                        && qnames.empty())
                    {
                        qabs = true;
                    }
                    else if (tree.get(tok).token == Token::Identifier)
                    {
                        qnames.push_back(tree.identifier(tok));
                    }
                }
            }
            if (!qnames.empty() || qabs)
            {
                qnames.push_back(tree.identifier(token));
                r = qualified_lookup(
                    scope,
                    qnames,
                    tree.get(token).span.range.begin,
                    qabs
                );
            }
            else
            {
                r = lookup(
                    scope,
                    tree.identifier(token),
                    tree.get(token).span.range.begin
                );
            }
            explicit_args =
                explicit_template_arguments(tree, trailing_tid, scope);
        }
        else
        {
            r = lookup_syntax(tree, name, scope);
        }
        auto name_tokens = tree.tokens(name, 256);
        bool adl = !spliced_function && !trailing_tid && name_tokens.size() == 1
                   && tree.get(name_tokens.front()).token == Token::Identifier;
        if (adl)
        {
            auto fn_name = tree.identifier(name_tokens.front());
            bool is_intrinsic =
                fn_name == "MemoryBarrier" || fn_name == "_ReadWriteBarrier"
                || fn_name == "__faststorefence"
                || fn_name == "__atomic_thread_fence"
                || fn_name == "__atomic_signal_fence"
                || fn_name == "__atomic_always_lock_free"
                || fn_name == "__atomic_is_lock_free"
                || fn_name == "__atomic_store" || fn_name == "__atomic_load"
                || fn_name == "__atomic_exchange"
                || fn_name == "__atomic_compare_exchange"
                || fn_name == "__atomic_compare_exchange_n"
                || fn_name == "__atomic_fetch_and"
                || fn_name == "__atomic_fetch_or"
                || fn_name == "__atomic_fetch_xor"
                || fn_name == "__atomic_and_fetch"
                || fn_name == "__atomic_or_fetch"
                || fn_name == "__atomic_xor_fetch"
                || fn_name == "__atomic_test_and_set"
                || fn_name == "__atomic_clear"
                || fn_name == "__builtin_coro_done"
                || fn_name == "__builtin_coro_resume"
                || fn_name == "__builtin_coro_destroy"
                || fn_name == "_InterlockedExchange64"
                || fn_name == "_InterlockedExchange"
                || fn_name == "__atomic_exchange_n"
                || fn_name == "_InterlockedExchangeAdd64"
                || fn_name == "_InterlockedExchangeAdd"
                || fn_name == "__atomic_fetch_add"
                || fn_name == "__atomic_add_fetch"
                || fn_name == "__atomic_sub_fetch"
                || fn_name == "__atomic_fetch_sub"
                || fn_name == "_InterlockedIncrement64"
                || fn_name == "_InterlockedIncrement"
                || fn_name == "_InterlockedDecrement64"
                || fn_name == "_InterlockedDecrement"
                || fn_name == "_InterlockedCompareExchange64"
                || fn_name == "_InterlockedCompareExchange"
                || fn_name == "__atomic_load_n" || fn_name == "__atomic_store_n"
                || fn_name == "__builtin_launder"
                || fn_name == "__builtin_addressof"
                || fn_name == "__luna_platform_type"
                || fn_name == "__luna_architecture_type"
                || fn_name == "__builtin_is_constant_evaluated"
                || fn_name == "__builtin_is_within_lifetime"
                || fn_name == "__builtin_bswap16"
                || fn_name == "__builtin_bswap32"
                || fn_name == "__builtin_bswap64" || fn_name == "__builtin_clz"
                || fn_name == "__builtin_clzll" || fn_name == "__builtin_ctz"
                || fn_name == "__builtin_ctzll"
                || fn_name == "__builtin_popcount"
                || fn_name == "__builtin_popcountll"
                || fn_name == "__builtin_FILE"
                || fn_name == "__builtin_FUNCTION"
                || fn_name == "__builtin_LINE" || fn_name == "__builtin_COLUMN"
                || fn_name == "__builtin_debugtrap"
                || fn_name == "__builtin_trap"
                || fn_name == "__builtin_ia32_pause"
                || fn_name == "__luna_pause" || fn_name == "__luna_ud2"
                || fn_name == "__builtin_readgsqword"
                || fn_name == "__luna_readgs64"
                || fn_name == "__builtin_huge_valf"
                || fn_name == "__builtin_huge_val"
                || fn_name == "__builtin_nanf" || fn_name == "__builtin_nan"
                || fn_name == "__builtin_inff" || fn_name == "__builtin_inf"
                || fn_name == "__builtin_isnan" || fn_name == "__builtin_isinf"
                || fn_name == "__builtin_isfinite"
                || fn_name == "__builtin_isnormal"
                || fn_name == "__builtin_signbit" || fn_name == "__builtin_fabs"
                || fn_name == "__builtin_fabsf" || fn_name == "__builtin_fabsl"
                || fn_name == "__builtin_copysign"
                || fn_name == "__builtin_copysignf"
                || fn_name == "__builtin_copysignl"
                || fn_name == "__builtin_va_start"
                || fn_name == "__builtin_va_end"
                || fn_name == "__builtin_va_copy";
            bool has_user_def = false;
            if (r.status == Status::Valid)
            {
                for (auto sym : r.symbols)
                {
                    if (defined_functions_.contains(sym))
                    {
                        has_user_def = true;
                        break;
                    }
                }
            }
            if (is_intrinsic && !has_user_def)
            {
                std::vector<EvalExpr> ivals;
                if (auto list = tree.direct(n, "expression-list"))
                {
                    auto args_node = tree.direct(list, "initializer-list");
                    if (args_node)
                    {
                        for (auto [a, expand] : argument_items(
                                 tree,
                                 args_node,
                                 "initializer-list",
                                 "initializer-clause"
                             ))
                        {
                            if (expand)
                            {
                                fail(
                                    Error::Unsupported,
                                    "intrinsic argument pack expansion"
                                );
                            }
                            ivals.push_back(expression(tree, a, scope, b));
                        }
                    }
                }
                if (fn_name == "__luna_platform_type"
                    || fn_name == "__luna_architecture_type")
                {
                    if (!ivals.empty())
                    {
                        fail(Error::Type, "target builtin expects 0 arguments");
                    }
                    bool platform = fn_name == "__luna_platform_type";
                    // All current code generators target x86-64 (ABI value 2).
                    auto value = platform ? std::uint8_t(opt_.platform) : 2;
                    auto type = types_.builtin(Builtin::UChar);
                    auto fmt = types_.integral(type)->format;
                    auto result = lookup(
                        scope, platform ? "platform_type" : "architecture_type",
                        tree.get(n).span.range.begin
                    );
                    if (result.status == Status::Valid && result.symbols.size() == 1)
                    {
                        auto& decl = scopes_.get(result.symbols.front());
                        if (decl.kind == NameKind::Type
                            && types_.get(decl.type).kind == TypeKind::Enum
                            && types_.get(decl.type).element == type)
                        {
                            type = decl.type;
                        }
                    }
                    return {{type}, b.integer(Integer::make(fmt, value))};
                }
                if (fn_name == "__builtin_is_constant_evaluated")
                {
                    if (!ivals.empty())
                    {
                        fail(
                            Error::Type,
                            "__builtin_is_constant_evaluated expects 0 "
                            "arguments"
                        );
                    }
                    auto dst = b.reg();
                    b.emit({.op = vm::Op::IsConsteval, .dst = dst});
                    return {{types_.builtin(Builtin::Bool)}, dst};
                }
                if (fn_name == "__builtin_is_within_lifetime")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "__builtin_is_within_lifetime expects 1 argument"
                        );
                    }
                    auto pt = decay(types_, ivals[0].expr.type);
                    if (types_.get(pt).kind != TypeKind::Pointer)
                    {
                        fail(
                            Error::Type,
                            "__builtin_is_within_lifetime expects pointer"
                        );
                    }
                    auto dst = b.reg();
                    b.emit(
                        {.op  = vm::Op::WithinLifetime,
                         .dst = dst,
                         .a   = value_reg(b, ivals[0])}
                    );
                    return {{types_.builtin(Builtin::Bool)}, dst};
                }
                if (fn_name == "__builtin_debugtrap"
                    || fn_name == "__builtin_trap" || fn_name == "__luna_ud2")
                {
                    if (!ivals.empty())
                    {
                        fail(Error::Type, "trap intrinsic expects 0 arguments");
                    }
                    (void)emit_backend_intrinsic_call(
                        b,
                        fn_name,
                        types_.builtin(Builtin::Void),
                        {},
                        {},
                        tree.get(n).span.file,
                        n
                    );
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_ia32_pause"
                    || fn_name == "__luna_pause")
                {
                    if (!ivals.empty())
                    {
                        fail(
                            Error::Type,
                            "pause intrinsic expects 0 arguments"
                        );
                    }
                    (void)emit_backend_intrinsic_call(
                        b,
                        fn_name,
                        types_.builtin(Builtin::Void),
                        {},
                        {},
                        tree.get(n).span.file,
                        n
                    );
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_readgsqword"
                    || fn_name == "__luna_readgs64")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "readgs intrinsic expects 1 argument"
                        );
                    }
                    auto u64_t = types_.builtin(Builtin::ULongLong);
                    auto arg   = converted(b, ivals[0], u64_t);
                    std::array<TypeId, 1>        ptypes{u64_t};
                    std::array<std::uint32_t, 1> pargs{arg};
                    auto dst = emit_backend_intrinsic_call(
                        b,
                        fn_name,
                        u64_t,
                        ptypes,
                        pargs,
                        tree.get(n).span.file,
                        n
                    );
                    return {{u64_t}, dst};
                }
                if (fn_name == "__builtin_va_start")
                {
                    if (ivals.size() != 2)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_start expects 2 arguments"
                        );
                    }
                    if (ivals[0].address == vm::invalid)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_start requires lvalue va_list"
                        );
                    }
                    auto va_ptr = b.reg();
                    b.emit({.op = vm::Op::VAStart, .dst = va_ptr});
                    b.emit(
                        {.op = vm::Op::Store,
                         .a  = ivals[0].address,
                         .b  = va_ptr}
                    );
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_va_end")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_end expects 1 argument"
                        );
                    }
                    if (ivals[0].address == vm::invalid)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_end requires lvalue va_list"
                        );
                    }
                    auto z = b.reg();
                    b.emit({.op = vm::Op::Null, .dst = z});
                    b.emit(
                        {.op = vm::Op::Store, .a = ivals[0].address, .b = z}
                    );
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_va_copy")
                {
                    if (ivals.size() != 2)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_copy expects 2 arguments"
                        );
                    }
                    if (ivals[0].address == vm::invalid)
                    {
                        fail(
                            Error::Type,
                            "__builtin_va_copy requires lvalue destination "
                            "va_list"
                        );
                    }
                    auto src_v = value_reg(b, ivals[1]);
                    b.emit(
                        {.op = vm::Op::Store, .a = ivals[0].address, .b = src_v}
                    );
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_launder")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "__builtin_launder expects 1 argument"
                        );
                    }
                    auto pt = decay(types_, ivals[0].expr.type);
                    if (types_.get(pt).kind != TypeKind::Pointer)
                    {
                        fail(Error::Type, "__builtin_launder expects pointer");
                    }
                    return {{types_.unqualify(pt)}, value_reg(b, ivals[0])};
                }
                if (fn_name == "__builtin_addressof")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "__builtin_addressof expects 1 argument"
                        );
                    }
                    auto& x = ivals[0];
                    if (x.union_owner != vm::invalid)
                    {
                        auto ptr = b.reg();
                        b.emit(
                            {.op  = vm::Op::Project,
                             .dst = ptr,
                             .a   = x.union_owner,
                             .aux = x.union_slot}
                        );
                        return {{types_.pointer(x.expr.type)}, ptr};
                    }
                    if (x.address != vm::invalid)
                    {
                        return {{types_.pointer(x.expr.type)}, x.address};
                    }
                    if (x.object != vm::invalid)
                    {
                        return {
                            {types_.pointer(x.expr.type)},
                            b.objects.at(x.object).address
                        };
                    }
                    if (auto gid = ensure_constant_global(x.symbol))
                    {
                        return {
                            {types_.pointer(x.expr.type)},
                            b.global_addr(*gid)
                        };
                    }
                    return {
                        {types_.pointer(x.expr.type)},
                        x.reg != vm::invalid ? x.reg : b.trap(true)
                    };
                }
                if (fn_name == "__builtin_FILE"
                    || fn_name == "__builtin_FUNCTION")
                {
                    std::string sv = (fn_name == "__builtin_FILE")
                                         ? "<source>"
                                         : "<function>";
                    auto        pt = types_.pointer(
                        types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                    );
                    return {{pt}, static_string(b, Builtin::Char, sv)};
                }
                if (fn_name == "__builtin_LINE"
                    || fn_name == "__builtin_COLUMN")
                {
                    auto ut = types_.builtin(Builtin::UInt);
                    return {
                        {ut},
                        b.integer(Integer::make(types_.integral(ut)->format, 1))
                    };
                }
                if (fn_name == "__builtin_huge_valf"
                    || fn_name == "__builtin_inff")
                {
                    return {
                        {types_.builtin(Builtin::Float)},
                        b.floating(Floating{32, 0x7F800000ull})
                    };
                }
                if (fn_name == "__builtin_huge_val"
                    || fn_name == "__builtin_inf")
                {
                    return {
                        {types_.builtin(Builtin::Double)},
                        b.floating(Floating{64, 0x7FF0'0000'0000'0000ull})
                    };
                }
                if (fn_name == "__builtin_nanf")
                {
                    return {
                        {types_.builtin(Builtin::Float)},
                        b.floating(Floating{32, 0x7FC00000ull})
                    };
                }
                if (fn_name == "__builtin_nan")
                {
                    return {
                        {types_.builtin(Builtin::Double)},
                        b.floating(Floating{64, 0x7FF8'0000'0000'0000ull})
                    };
                }
                auto emit_fabs = [&](std::uint32_t v,
                                     std::uint8_t  w) -> std::uint32_t
                {
                    auto zero     = b.floating(Floating{w, 0ull});
                    auto dst      = b.reg();
                    auto lt       = b.binary(vm::Op::Lt, v, zero);
                    auto br1      = b.emit({.op = vm::Op::Branch, .a = lt});
                    b.code[br1].b = b.pc();
                    b.move(dst, b.unary(vm::Op::Neg, v));
                    auto j1         = b.emit({.op = vm::Op::Jump});
                    b.code[br1].aux = b.pc();
                    auto eq         = b.binary(vm::Op::Eq, v, zero);
                    auto br2        = b.emit({.op = vm::Op::Branch, .a = eq});
                    b.code[br2].b   = b.pc();
                    b.move(dst, zero);
                    auto j2         = b.emit({.op = vm::Op::Jump});
                    b.code[br2].aux = b.pc();
                    b.move(dst, v);
                    auto done      = b.pc();
                    b.code[j1].aux = done;
                    b.code[j2].aux = done;
                    return dst;
                };
                if (fn_name == "__builtin_fabsf" || fn_name == "__builtin_fabs"
                    || fn_name == "__builtin_fabsl")
                {
                    if (ivals.size() != 1)
                    {
                        fail(Error::Type, "__builtin_fabs expects 1 argument");
                    }
                    bool f32       = (fn_name == "__builtin_fabsf");
                    auto rtype     = f32 ? types_.builtin(Builtin::Float)
                                     : fn_name == "__builtin_fabsl"
                                         ? types_.builtin(Builtin::LongDouble)
                                         : types_.builtin(Builtin::Double);
                    std::uint8_t w = f32 ? 32u : 64u;
                    auto         v = converted(b, ivals[0], rtype);
                    return {{rtype}, emit_fabs(v, w)};
                }
                if (fn_name == "__builtin_copysignf"
                    || fn_name == "__builtin_copysign"
                    || fn_name == "__builtin_copysignl")
                {
                    if (ivals.size() != 2)
                    {
                        fail(
                            Error::Type,
                            "__builtin_copysign expects 2 arguments"
                        );
                    }
                    bool f32         = (fn_name == "__builtin_copysignf");
                    auto rtype       = f32 ? types_.builtin(Builtin::Float)
                                       : fn_name == "__builtin_copysignl"
                                           ? types_.builtin(Builtin::LongDouble)
                                           : types_.builtin(Builtin::Double);
                    std::uint8_t w   = f32 ? 32u : 64u;
                    auto         xv  = converted(b, ivals[0], rtype);
                    auto         yv  = converted(b, ivals[1], rtype);
                    auto         mag = emit_fabs(xv, w);
                    auto         zero     = b.floating(Floating{w, 0ull});
                    auto         neg_cond = b.binary(vm::Op::Lt, yv, zero);
                    auto         dst      = b.reg();
                    auto br = b.emit({.op = vm::Op::Branch, .a = neg_cond});
                    b.code[br].b = b.pc();
                    b.move(dst, b.unary(vm::Op::Neg, mag));
                    auto j         = b.emit({.op = vm::Op::Jump});
                    b.code[br].aux = b.pc();
                    b.move(dst, mag);
                    b.code[j].aux = b.pc();
                    return {{rtype}, dst};
                }
                if (fn_name == "__builtin_isnan" || fn_name == "__builtin_isinf"
                    || fn_name == "__builtin_isfinite"
                    || fn_name == "__builtin_isnormal"
                    || fn_name == "__builtin_signbit")
                {
                    if (ivals.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "floating classification intrinsic expects 1 "
                            "argument"
                        );
                    }
                    auto ft = decay(types_, ivals[0].expr.type);
                    bool is_f32 =
                        (types_.get(ft).kind == TypeKind::Builtin
                         && types_.get(ft).builtin == Builtin::Float);
                    auto calc_t    = is_f32 ? types_.builtin(Builtin::Float)
                                            : types_.builtin(Builtin::Double);
                    std::uint8_t w = is_f32 ? 32u : 64u;
                    auto         v = converted(b, ivals[0], calc_t);
                    auto         pinf = b.floating(
                        Floating{
                            w,
                            w == 32 ? 0x7F800000ull : 0x7FF0'0000'0000'0000ull
                        }
                    );
                    auto ninf = b.floating(
                        Floating{
                            w,
                            w == 32 ? 0xFF800000ull : 0xFFF0'0000'0000'0000ull
                        }
                    );
                    auto bool_t = types_.builtin(Builtin::Bool);
                    if (fn_name == "__builtin_isnan")
                    {
                        return {{bool_t}, b.binary(vm::Op::Ne, v, v)};
                    }
                    if (fn_name == "__builtin_signbit")
                    {
                        auto zero  = b.floating(Floating{w, 0ull});
                        auto lt    = b.binary(vm::Op::Lt, v, zero);
                        auto int_t = types_.builtin(Builtin::Int);
                        return {
                            {int_t},
                            b.cast(lt, types_.integral(int_t)->format)
                        };
                    }
                    auto emit_branch_bool =
                        [&](std::uint32_t cond,
                            auto&&        if_true,
                            auto&&        if_false) -> std::uint32_t
                    {
                        auto out = b.reg();
                        auto br  = b.emit({.op = vm::Op::Branch, .a = cond});
                        b.code[br].b = b.pc();
                        b.move(out, if_true());
                        auto j         = b.emit({.op = vm::Op::Jump});
                        b.code[br].aux = b.pc();
                        b.move(out, if_false());
                        b.code[j].aux = b.pc();
                        return out;
                    };
                    if (fn_name == "__builtin_isinf")
                    {
                        auto eq_p = b.binary(vm::Op::Eq, v, pinf);
                        auto res  = emit_branch_bool(
                            eq_p,
                            [&]
                            {
                                return b.integer(Integer::truth(true));
                            },
                            [&]
                            {
                                return b.binary(vm::Op::Eq, v, ninf);
                            }
                        );
                        return {{bool_t}, res};
                    }
                    auto is_fin = [&]() -> std::uint32_t
                    {
                        auto not_nan = b.binary(vm::Op::Eq, v, v);
                        return emit_branch_bool(
                            not_nan,
                            [&]
                            {
                                auto not_p = b.binary(vm::Op::Ne, v, pinf);
                                return emit_branch_bool(
                                    not_p,
                                    [&]
                                    {
                                        return b.binary(vm::Op::Ne, v, ninf);
                                    },
                                    [&]
                                    {
                                        return b.integer(Integer::truth(false));
                                    }
                                );
                            },
                            [&]
                            {
                                return b.integer(Integer::truth(false));
                            }
                        );
                    };
                    if (fn_name == "__builtin_isfinite")
                    {
                        return {{bool_t}, is_fin()};
                    }
                    auto min_norm = b.floating(
                        Floating{
                            w,
                            w == 32 ? 0x00800000ull : 0x0010'0000'0000'0000ull
                        }
                    );
                    auto fin = is_fin();
                    auto res = emit_branch_bool(
                        fin,
                        [&]
                        {
                            return b
                                .binary(vm::Op::Ge, emit_fabs(v, w), min_norm);
                        },
                        [&]
                        {
                            return b.integer(Integer::truth(false));
                        }
                    );
                    return {{bool_t}, res};
                }
                if (fn_name == "__builtin_bswap16"
                    || fn_name == "__builtin_bswap32"
                    || fn_name == "__builtin_bswap64")
                {
                    if (ivals.size() != 1)
                    {
                        fail(Error::Type, "__builtin_bswap expects 1 argument");
                    }
                    auto ty     = fn_name == "__builtin_bswap16"
                                      ? types_.builtin(Builtin::UShort)
                                  : fn_name == "__builtin_bswap32"
                                      ? types_.builtin(Builtin::UInt)
                                      : types_.builtin(Builtin::ULongLong);
                    auto fmt    = types_.integral(ty)->format;
                    auto v      = converted(b, ivals[0], ty);
                    auto maskFF = b.integer(Integer::make(fmt, 0xFFull));
                    std::uint64_t bytes = fmt.width / 8;
                    auto          acc   = b.integer(Integer::make(fmt, 0));
                    for (std::uint64_t bi = 0; bi < bytes; ++bi)
                    {
                        auto sh_r = b.integer(Integer::make(fmt, bi * 8));
                        auto sh_l =
                            b.integer(Integer::make(fmt, (bytes - 1 - bi) * 8));
                        auto byte = b.binary(
                            vm::Op::And,
                            b.binary(vm::Op::Shr, v, sh_r),
                            maskFF
                        );
                        acc = b.binary(
                            vm::Op::Or,
                            acc,
                            b.binary(vm::Op::Shl, byte, sh_l)
                        );
                    }
                    return {{ty}, acc};
                }
                if (fn_name == "__builtin_clz" || fn_name == "__builtin_clzll"
                    || fn_name == "__builtin_ctz"
                    || fn_name == "__builtin_ctzll"
                    || fn_name == "__builtin_popcount"
                    || fn_name == "__builtin_popcountll")
                {
                    if (ivals.size() != 1)
                    {
                        fail(Error::Type, "bit builtin expects 1 argument");
                    }
                    bool is64 = fn_name.ends_with("ll");
                    auto uty  = is64 ? types_.builtin(Builtin::ULongLong)
                                     : types_.builtin(Builtin::UInt);
                    auto ufmt = types_.integral(uty)->format;
                    auto ity  = types_.builtin(Builtin::Int);
                    auto ifmt = types_.integral(ity)->format;
                    auto v    = b.reg();
                    b.move(v, converted(b, ivals[0], uty));
                    auto cnt = b.reg();
                    b.move(cnt, b.integer(Integer::make(ifmt, 0)));
                    auto zero  = b.integer(Integer::make(ufmt, 0));
                    auto one_u = b.integer(Integer::make(ufmt, 1));
                    auto one_i = b.integer(Integer::make(ifmt, 1));
                    if (fn_name.starts_with("__builtin_popcount"))
                    {
                        auto loop = b.pc();
                        auto cond = b.binary(vm::Op::Ne, v, zero);
                        auto br   = b.emit({.op = vm::Op::Branch, .a = cond});
                        b.code[br].b = b.pc();
                        auto bit =
                            b.cast(b.binary(vm::Op::And, v, one_u), ifmt);
                        b.move(cnt, b.binary(vm::Op::Add, cnt, bit));
                        b.move(v, b.binary(vm::Op::Shr, v, one_u));
                        b.emit({.op = vm::Op::Jump, .aux = loop});
                        b.code[br].aux = b.pc();
                    }
                    else if (fn_name.starts_with("__builtin_ctz"))
                    {
                        auto loop = b.pc();
                        auto cond = b.binary(
                            vm::Op::Eq,
                            b.binary(vm::Op::And, v, one_u),
                            zero
                        );
                        auto br = b.emit({.op = vm::Op::Branch, .a = cond});
                        b.code[br].b = b.pc();
                        b.move(cnt, b.binary(vm::Op::Add, cnt, one_i));
                        b.move(v, b.binary(vm::Op::Shr, v, one_u));
                        b.emit({.op = vm::Op::Jump, .aux = loop});
                        b.code[br].aux = b.pc();
                    }
                    else
                    {
                        auto top = b.integer(
                            Integer::make(ufmt, 1ull << (ufmt.width - 1))
                        );
                        auto loop = b.pc();
                        auto cond = b.binary(
                            vm::Op::Eq,
                            b.binary(vm::Op::And, v, top),
                            zero
                        );
                        auto br = b.emit({.op = vm::Op::Branch, .a = cond});
                        b.code[br].b = b.pc();
                        b.move(cnt, b.binary(vm::Op::Add, cnt, one_i));
                        b.move(v, b.binary(vm::Op::Shl, v, one_u));
                        b.emit({.op = vm::Op::Jump, .aux = loop});
                        b.code[br].aux = b.pc();
                    }
                    return {{ity}, cnt};
                }
                if (fn_name == "__atomic_add_fetch"
                    || fn_name == "__atomic_sub_fetch"
                    || fn_name == "__atomic_fetch_sub")
                {
                    if (ivals.size() != 3)
                    {
                        fail(Error::Type, "atomic add/sub intrinsic arity");
                    }
                    auto  pt_id = decay(types_, ivals[0].expr.type);
                    auto& pt    = types_.get(pt_id);
                    if (pt.kind != TypeKind::Pointer)
                    {
                        fail(Error::Type, "atomic intrinsic requires pointer");
                    }
                    auto elem = types_.unqualify(pt.element);
                    auto fmt  = types_.integral(elem);
                    if (!fmt)
                    {
                        fail(
                            Error::Unsupported,
                            "atomic intrinsic requires integer pointer"
                        );
                    }
                    auto pr = value_reg(b, ivals[0]);
                    auto vr = converted(b, ivals[1], elem);
                    (void)value_reg(b, ivals[2]);
                    std::uint32_t old = vm::invalid;
                    if (!fmt->format.boolean
                        && (fmt->format.width == 32 || fmt->format.width == 64))
                    {
                        auto delta = fn_name == "__atomic_add_fetch"
                                         ? vr
                                         : b.unary(vm::Op::Neg, vr);
                        old        = b.atomic_rmw(
                            vm::Op::AtomicXAdd,
                            pr,
                            delta,
                            fmt->format
                        );
                        if (fn_name == "__atomic_fetch_sub")
                        {
                            return {{elem}, old};
                        }
                        return {{elem}, b.binary(vm::Op::Add, old, delta)};
                    }
                    else
                    {
                        b.fence();
                        old = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = old,
                             .a      = pr,
                             .aux    = 1u,
                             .format = fmt->format}
                        );
                        auto pf = types_.integral(types_.promote(elem))->format;
                        auto nv = b.cast(
                            b.binary(
                                fn_name == "__atomic_add_fetch" ? vm::Op::Add
                                                                : vm::Op::Sub,
                                b.cast(old, pf),
                                b.cast(vr, pf)
                            ),
                            fmt->format
                        );
                        b.emit(
                            {.op = vm::Op::Store, .a = pr, .b = nv, .aux = 1u}
                        );
                        b.fence();
                        return {
                            {elem},
                            fn_name == "__atomic_fetch_sub" ? old : nv
                        };
                    }
                }
                if (fn_name == "MemoryBarrier" || fn_name == "_ReadWriteBarrier"
                    || fn_name == "__faststorefence"
                    || fn_name == "__atomic_thread_fence"
                    || fn_name == "__atomic_signal_fence")
                {
                    if (fn_name == "__atomic_thread_fence"
                        || fn_name == "__atomic_signal_fence")
                    {
                        if (ivals.size() != 1)
                        {
                            fail(Error::Type, "atomic fence arity");
                        }
                        (void)value_reg(b, ivals[0]);
                    }
                    else if (!ivals.empty())
                    {
                        fail(Error::Type, "barrier intrinsic arity");
                    }
                    b.fence();
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__atomic_always_lock_free"
                    || fn_name == "__atomic_is_lock_free")
                {
                    if (ivals.size() != 2)
                    {
                        fail(Error::Type, "atomic lock_free arity");
                    }
                    auto sz_r = value_reg(b, ivals[0]);
                    (void)value_reg(b, ivals[1]);
                    return {
                        {types_.builtin(Builtin::Bool)},
                        b.binary(
                            vm::Op::Le,
                            sz_r,
                            b.integer(
                                Integer::make(
                                    types_.integral(size_type())->format,
                                    8
                                )
                            )
                        )
                    };
                }
                if (fn_name == "__atomic_store" || fn_name == "__atomic_load")
                {
                    if (ivals.size() != 3)
                    {
                        fail(Error::Type, "__atomic_load/store arity");
                    }
                    auto p0 = value_reg(b, ivals[0]),
                         p1 = value_reg(b, ivals[1]);
                    (void)value_reg(b, ivals[2]);
                    auto pt   = types_.get(decay(types_, ivals[0].expr.type));
                    auto elem = pt.kind == TypeKind::Pointer
                                    ? types_.unqualify(pt.element)
                                    : types_.builtin(Builtin::ULongLong);
                    auto fmt  = types_.representation(elem);
                    if (fn_name == "__atomic_store")
                    {
                        auto v = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = v,
                             .a      = p1,
                             .format = fmt ? fmt->format : IntFormat{}}
                        );
                        b.fence();
                        b.emit(
                            {.op = vm::Op::Store, .a = p0, .b = v, .aux = 1u}
                        );
                        b.fence();
                    }
                    else
                    {
                        auto v = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = v,
                             .a      = p0,
                             .aux    = 1u,
                             .format = fmt ? fmt->format : IntFormat{}}
                        );
                        b.fence();
                        b.emit({.op = vm::Op::Store, .a = p1, .b = v});
                    }
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__atomic_exchange")
                {
                    if (ivals.size() != 4)
                    {
                        fail(Error::Type, "__atomic_exchange arity");
                    }
                    auto p0 = value_reg(b, ivals[0]),
                         p1 = value_reg(b, ivals[1]),
                         p2 = value_reg(b, ivals[2]);
                    (void)value_reg(b, ivals[3]);
                    auto pt   = types_.get(decay(types_, ivals[0].expr.type));
                    auto elem = pt.kind == TypeKind::Pointer
                                    ? types_.unqualify(pt.element)
                                    : types_.builtin(Builtin::ULongLong);
                    auto fmt  = types_.representation(elem);
                    auto des  = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = des,
                         .a      = p1,
                         .format = fmt ? fmt->format : IntFormat{}}
                    );
                    std::uint32_t old = vm::invalid;
                    if (fmt && !fmt->format.boolean
                        && (fmt->format.width == 32 || fmt->format.width == 64))
                    {
                        old = b.atomic_rmw(
                            vm::Op::AtomicXchg,
                            p0,
                            des,
                            fmt->format
                        );
                    }
                    else
                    {
                        b.fence();
                        old = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = old,
                             .a      = p0,
                             .aux    = 1u,
                             .format = fmt ? fmt->format : IntFormat{}}
                        );
                        b.emit(
                            {.op = vm::Op::Store, .a = p0, .b = des, .aux = 1u}
                        );
                        b.fence();
                    }
                    b.emit({.op = vm::Op::Store, .a = p2, .b = old});
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__atomic_compare_exchange"
                    || fn_name == "__atomic_compare_exchange_n")
                {
                    if (ivals.size() != 6)
                    {
                        fail(Error::Type, "__atomic_compare_exchange arity");
                    }
                    auto p0   = value_reg(b, ivals[0]),
                         pexp = value_reg(b, ivals[1]);
                    (void)value_reg(b, ivals[3]);
                    (void)value_reg(b, ivals[4]);
                    (void)value_reg(b, ivals[5]);
                    auto pt   = types_.get(decay(types_, ivals[0].expr.type));
                    auto elem = pt.kind == TypeKind::Pointer
                                    ? types_.unqualify(pt.element)
                                    : types_.builtin(Builtin::ULongLong);
                    auto fmt  = types_.representation(elem);
                    auto expv = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = expv,
                         .a      = pexp,
                         .format = fmt ? fmt->format : IntFormat{}}
                    );
                    std::uint32_t desv = vm::invalid;
                    if (fn_name == "__atomic_compare_exchange")
                    {
                        auto pdes = value_reg(b, ivals[2]);
                        desv      = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = desv,
                             .a      = pdes,
                             .format = fmt ? fmt->format : IntFormat{}}
                        );
                    }
                    else
                    {
                        desv = converted(b, ivals[2], elem);
                    }
                    std::uint32_t old = vm::invalid;
                    if (fmt && !fmt->format.boolean
                        && (fmt->format.width == 32 || fmt->format.width == 64))
                    {
                        old = b.atomic_cas(p0, expv, desv, fmt->format);
                    }
                    else
                    {
                        b.fence();
                        old = b.reg();
                        b.emit(
                            {.op     = vm::Op::Load,
                             .dst    = old,
                             .a      = p0,
                             .aux    = 1u,
                             .format = fmt ? fmt->format : IntFormat{}}
                        );
                        auto eq      = b.binary(vm::Op::Eq, old, expv);
                        auto br      = b.emit({.op = vm::Op::Branch, .a = eq});
                        b.code[br].b = b.pc();
                        b.emit(
                            {.op = vm::Op::Store, .a = p0, .b = desv, .aux = 1u}
                        );
                        b.code[br].aux = b.pc();
                        b.fence();
                    }
                    auto ok         = b.binary(vm::Op::Eq, old, expv);
                    auto br2        = b.emit({.op = vm::Op::Branch, .a = ok});
                    b.code[br2].aux = b.pc();
                    b.emit({.op = vm::Op::Store, .a = pexp, .b = old});
                    b.code[br2].b = b.pc();
                    return {{types_.builtin(Builtin::Bool)}, ok};
                }
                if (fn_name == "__atomic_fetch_and"
                    || fn_name == "__atomic_fetch_or"
                    || fn_name == "__atomic_fetch_xor"
                    || fn_name == "__atomic_and_fetch"
                    || fn_name == "__atomic_or_fetch"
                    || fn_name == "__atomic_xor_fetch")
                {
                    if (ivals.size() != 3)
                        fail(Error::Type, "atomic bitwise rmw arity");
                    auto pt = types_.get(decay(types_, ivals[0].expr.type));
                    if (pt.kind != TypeKind::Pointer
                        || contains(types_.get(pt.element).cv, CV::Const))
                        fail(Error::Type, "atomic bitwise rmw requires mutable storage");
                    auto elem = types_.unqualify(pt.element);
                    auto fmt = types_.integral(elem);
                    if (!fmt || fmt->format.boolean)
                        fail(Error::Type, "atomic bitwise rmw requires integer storage");
                    auto pr = value_reg(b, ivals[0]);
                    auto vr = converted(b, ivals[1], elem);
                    (void)value_reg(b, ivals[2]);
                    auto op = (fn_name == "__atomic_fetch_and" || fn_name == "__atomic_and_fetch")
                                  ? vm::Op::And
                              : (fn_name == "__atomic_fetch_or" || fn_name == "__atomic_or_fetch")
                                  ? vm::Op::Or : vm::Op::Xor;
                    // Evaluate arguments once. Another CPU may update any bit
                    // between the load and CAS, so recompute on every retry.
                    auto retry = b.pc();
                    auto old = b.reg();
                    b.emit({.op = vm::Op::Load, .dst = old, .a = pr,
                            .aux = 1u, .format = fmt->format});
                    auto desired = b.binary(op, old, vr);
                    auto observed = b.atomic_cas(pr, old, desired, fmt->format);
                    auto success = b.binary(vm::Op::Eq, old, observed);
                    auto branch = b.emit({.op = vm::Op::Branch, .a = success});
                    b.code[branch].aux = retry;
                    b.code[branch].b = b.pc();
                    return {{elem}, fn_name.ends_with("_fetch") ? desired : old};
                }
                if (fn_name == "__atomic_test_and_set")
                {
                    if (ivals.size() != 2)
                    {
                        fail(Error::Type, "__atomic_test_and_set arity");
                    }
                    auto pr = value_reg(b, ivals[0]);
                    (void)value_reg(b, ivals[1]);
                    auto uf =
                        types_.integral(types_.builtin(Builtin::UChar))->format;
                    b.fence();
                    auto old = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = old,
                         .a      = pr,
                         .aux    = 1u,
                         .format = uf}
                    );
                    b.emit(
                        {.op  = vm::Op::Store,
                         .a   = pr,
                         .b   = b.integer(Integer::make(uf, 1)),
                         .aux = 1u}
                    );
                    b.fence();
                    return {
                        {types_.builtin(Builtin::Bool)},
                        b.binary(
                            vm::Op::Ne,
                            old,
                            b.integer(Integer::make(uf, 0))
                        )
                    };
                }
                if (fn_name == "__atomic_clear")
                {
                    if (ivals.size() != 2)
                    {
                        fail(Error::Type, "__atomic_clear arity");
                    }
                    auto pr = value_reg(b, ivals[0]);
                    (void)value_reg(b, ivals[1]);
                    auto uf =
                        types_.integral(types_.builtin(Builtin::UChar))->format;
                    b.fence();
                    b.emit(
                        {.op  = vm::Op::Store,
                         .a   = pr,
                         .b   = b.integer(Integer::make(uf, 0)),
                         .aux = 1u}
                    );
                    b.fence();
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                if (fn_name == "__builtin_coro_done"
                    || fn_name == "__builtin_coro_resume"
                    || fn_name == "__builtin_coro_destroy")
                {
                    if (ivals.size() != 1)
                    {
                        fail(Error::Type, "coroutine builtin arity");
                    }
                    (void)value_reg(b, ivals[0]);
                    if (fn_name == "__builtin_coro_done")
                    {
                        return {
                            {types_.builtin(Builtin::Bool)},
                            b.integer(Integer::truth(true))
                        };
                    }
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                auto check_ptr =
                    [&](EvalExpr const& pe) -> std::pair<TypeId, IntFormat>
                {
                    auto  pt_id = decay(types_, pe.expr.type);
                    auto& pt    = types_.get(pt_id);
                    if (pt.kind != TypeKind::Pointer)
                    {
                        fail(Error::Type, "atomic intrinsic requires pointer");
                    }
                    auto elem = types_.unqualify(pt.element);
                    // Preserve pointer identity for assignment and dereference.
                    // Only the width of the underlying load/store is integral.
                    if (types_.get(elem).kind == TypeKind::Pointer
                        && (fn_name == "__atomic_load_n" || fn_name == "__atomic_store_n"))
                    {
                        if (fn_name == "__atomic_store_n"
                            && contains(types_.get(pt.element).cv, CV::Const))
                            fail(Error::Type, "atomic store to const pointer");
                        return {elem, IntFormat{static_cast<std::uint8_t>(
                            types_.target().pointer_bits), false, false}};
                    }
                    auto fmt  = types_.integral(elem);
                    if (!fmt
                        || (fmt->format.width != 1 && fmt->format.width != 8
                            && fmt->format.width != 16
                            && fmt->format.width != 32
                            && fmt->format.width != 64))
                    {
                        fail(
                            Error::Unsupported,
                            "atomic intrinsic requires integer pointer"
                        );
                    }
                    return {elem, fmt->format};
                };
                if (fn_name == "_InterlockedExchange64"
                    || fn_name == "_InterlockedExchange"
                    || fn_name == "__atomic_exchange_n"
                    || fn_name == "_InterlockedExchangeAdd64"
                    || fn_name == "_InterlockedExchangeAdd"
                    || fn_name == "__atomic_fetch_add")
                {
                    bool has_order = fn_name.starts_with("__atomic_");
                    if (ivals.size() != (has_order ? 3u : 2u))
                    {
                        fail(Error::Type, "atomic rmw intrinsic arity");
                    }
                    auto [elem, fmt] = check_ptr(ivals[0]);
                    auto pr          = value_reg(b, ivals[0]);
                    auto vr          = converted(b, ivals[1], elem);
                    if (has_order)
                    {
                        (void)value_reg(b, ivals[2]);
                    }
                    if (!fmt.boolean && (fmt.width == 32 || fmt.width == 64))
                    {
                        auto op = (fn_name == "_InterlockedExchange64"
                                   || fn_name == "_InterlockedExchange"
                                   || fn_name == "__atomic_exchange_n")
                                      ? vm::Op::AtomicXchg
                                      : vm::Op::AtomicXAdd;
                        return {{elem}, b.atomic_rmw(op, pr, vr, fmt)};
                    }
                    b.fence();
                    auto old = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = old,
                         .a      = pr,
                         .aux    = 1u,
                         .format = fmt}
                    );
                    bool is_xchg =
                        (fn_name == "_InterlockedExchange64"
                         || fn_name == "_InterlockedExchange"
                         || fn_name == "__atomic_exchange_n");
                    auto pf = types_.integral(types_.promote(elem))->format;
                    auto nv = is_xchg ? vr
                                      : b.cast(
                                            b.binary(
                                                vm::Op::Add,
                                                b.cast(old, pf),
                                                b.cast(vr, pf)
                                            ),
                                            fmt
                                        );
                    b.emit({.op = vm::Op::Store, .a = pr, .b = nv, .aux = 1u});
                    b.fence();
                    return {{elem}, old};
                }
                if (fn_name == "_InterlockedIncrement64"
                    || fn_name == "_InterlockedIncrement"
                    || fn_name == "_InterlockedDecrement64"
                    || fn_name == "_InterlockedDecrement")
                {
                    if (ivals.size() != 1)
                    {
                        fail(Error::Type, "atomic inc/dec intrinsic arity");
                    }
                    auto [elem, fmt] = check_ptr(ivals[0]);
                    auto pr          = value_reg(b, ivals[0]);
                    bool inc =
                        fn_name.find("Increment") != std::string_view::npos;
                    auto delta = b.integer(
                        Integer::make(fmt, inc ? 1ull : (0ull - 1ull))
                    );
                    auto old = b.atomic_rmw(vm::Op::AtomicXAdd, pr, delta, fmt);
                    auto pf  = types_.integral(types_.promote(elem))->format;
                    auto res = b.cast(
                        b.binary(
                            inc ? vm::Op::Add : vm::Op::Sub,
                            b.cast(old, pf),
                            b.integer(Integer::make(pf, 1))
                        ),
                        fmt
                    );
                    return {{elem}, res};
                }
                if (fn_name == "_InterlockedCompareExchange64"
                    || fn_name == "_InterlockedCompareExchange")
                {
                    if (ivals.size() != 3)
                    {
                        fail(Error::Type, "atomic cas intrinsic arity");
                    }
                    auto [elem, fmt] = check_ptr(ivals[0]);
                    auto pr          = value_reg(b, ivals[0]);
                    auto exch        = converted(b, ivals[1], elem);
                    auto cmp         = converted(b, ivals[2], elem);
                    return {{elem}, b.atomic_cas(pr, cmp, exch, fmt)};
                }
                if (fn_name == "__atomic_load_n")
                {
                    if (ivals.size() != 2)
                    {
                        fail(Error::Type, "__atomic_load_n arity");
                    }
                    auto [elem, fmt] = check_ptr(ivals[0]);
                    auto pr          = value_reg(b, ivals[0]);
                    (void)value_reg(b, ivals[1]);
                    auto r = b.reg();
                    b.emit(
                        {.op     = vm::Op::Load,
                         .dst    = r,
                         .a      = pr,
                         .aux    = 1u,
                         .format = fmt}
                    );
                    b.fence();
                    return {{elem}, r};
                }
                if (fn_name == "__atomic_store_n")
                {
                    if (ivals.size() != 3)
                    {
                        fail(Error::Type, "__atomic_store_n arity");
                    }
                    auto [elem, fmt] = check_ptr(ivals[0]);
                    (void)fmt;
                    auto pr = value_reg(b, ivals[0]);
                    auto vr = converted(b, ivals[1], elem);
                    (void)value_reg(b, ivals[2]);
                    b.fence();
                    b.emit({.op = vm::Op::Store, .a = pr, .b = vr, .aux = 1u});
                    b.fence();
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
            }
        }
        if (!adl && r.status != Status::Valid)
        {
            require(r.status, Error::Missing);
        }
        if (!spliced_function && r.status == Status::Valid
            && r.symbols.size() == 1)
        {
            auto  sym = r.symbols.front();
            auto& d   = scopes_.get(sym);
            if (!trailing_tid && d.kind == NameKind::Type)
            {
                Init init{
                    tree.direct(n, "expression-list"),
                    false,
                    true,
                    false
                };
                return eval_type_conversion(tree, d.type, init, scope, b);
            }
            if (trailing_tid && d.kind == NameKind::Template
                && !d.function_template)
            {
                TypeId ty =
                    instantiate_type_arguments(sym, std::move(explicit_args));
                Init init{
                    tree.direct(n, "expression-list"),
                    false,
                    true,
                    false
                };
                return eval_type_conversion(tree, ty, init, scope, b);
            }
        }
        std::vector<EvalExpr>      values;
        std::vector<std::uint32_t> argument_ends;
        std::vector<std::size_t>   temporary_ends;
        auto                       append = [&](EvalExpr v)
        {
            if (values.size() >= opt_.templates.arguments)
            {
                fail(Error::Budget, "expanded call argument budget");
            }
            values.push_back(v);
            argument_ends.push_back(b.pc());
            temporary_ends.push_back(b.temporaries.size());
        };
        std::vector<std::pair<NodeId, bool>> raw_call_items;
        bool                                 defer_braced_meta = false;
        if (r.status == Status::Valid && r.symbols.size() == 1)
        {
            if (auto sp = native_meta_specials_.find(r.symbols.front());
                sp != native_meta_specials_.end())
            {
                auto k = sp->second;
                if (k == NativeMetaSpecial::DefineAggregate
                    || k == NativeMetaSpecial::CanSubstitute
                    || k == NativeMetaSpecial::Substitute
                    || k == NativeMetaSpecial::DataMemberSpec)
                {
                    defer_braced_meta = true;
                }
            }
        }
        bool check_interp = false;
        if (r.status == Status::Valid && !r.symbols.empty())
        {
            auto& cn = scopes_.get(r.symbols.front()).name;
            if (cn == "println" || cn == "print" || cn == "format")
            {
                check_interp = true;
            }
        }
        auto list = tree.direct(n, "expression-list");
        if (list)
        {
            auto args = tree.direct(list, "initializer-list");
            if (!args)
            {
                fail(Error::Conflict, "missing call initializer-list");
            }
            raw_call_items = argument_items(
                tree,
                args,
                "initializer-list",
                "initializer-clause"
            );
            if (!defer_braced_meta)
            {
                bool first_arg = true;
                for (auto [a, expand] : raw_call_items)
                {
                    if (expand)
                    {
                        for (auto& ev : expand_pack_argument(tree, a, scope, b))
                        {
                            append(std::move(ev));
                        }
                    }
                    else if (first_arg && check_interp)
                    {
                        std::string           fmt_out;
                        std::vector<EvalExpr> extra_vals;
                        if (try_expand_interpolated_string(
                                tree,
                                a,
                                scope,
                                b,
                                fmt_out,
                                extra_vals
                            ))
                        {
                            auto elem = types_.qualify(
                                types_.builtin(Builtin::Char),
                                CV::Const
                            );
                            auto arr = types_.array(elem, fmt_out.size() + 1);
                            append(
                                {{arr, Category::LValue},
                                 static_string(b, Builtin::Char, fmt_out)}
                            );
                            for (auto& ev : extra_vals)
                            {
                                append(ev);
                            }
                        }
                        else
                        {
                            append(expression(tree, a, scope, b));
                        }
                    }
                    else
                    {
                        append(expression(tree, a, scope, b));
                    }
                    first_arg = false;
                }
            }
        }
        if (defer_braced_meta)
        {
            auto sym  = r.symbols.front();
            auto kind = native_meta_specials_.at(sym);
            publish(
                name,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(sym).syntax)
            );
            auto eval_meta = [&](NodeId arg_node) -> Reflection
            {
                return evaluate_reflection(tree, arg_node, scope);
            };
            auto extract_span = [&](NodeId arg_node) -> std::vector<Reflection>
            {
                auto ci = clause_init(tree, arg_node);
                if (ci.list && ci.expression)
                {
                    std::vector<Reflection> seq;
                    for (auto item : list_elements(tree, ci.expression))
                    {
                        auto sub = clause_init(tree, item);
                        if (!sub.expression)
                        {
                            fail(
                                Error::Type,
                                "expected reflection element in braced span"
                            );
                        }
                        seq.push_back(
                            evaluate_reflection(tree, sub.expression, scope)
                        );
                    }
                    return seq;
                }
                auto ev = expression(tree, arg_node, scope, b);
                if (ev.object != vm::invalid)
                {
                    if (auto it = b.meta_seq_objects.find(ev.object);
                        it != b.meta_seq_objects.end())
                    {
                        return meta_sequences_.at(it->second);
                    }
                }
                if (ev.symbol && constexpr_info_spans_.contains(ev.symbol))
                {
                    return meta_sequences_.at(
                        constexpr_info_spans_.at(ev.symbol)
                    );
                }
                return evaluate_meta_sequence(tree, arg_node, scope, &b);
            };
            if (kind == NativeMetaSpecial::DataMemberSpec)
            {
                if (raw_call_items.empty() || raw_call_items.size() > 2)
                {
                    fail(Error::Type, "data_member_spec arity");
                }
                auto tr = eval_meta(raw_call_items[0].first);
                if (tr.kind != ReflectKind::Type)
                {
                    fail(
                        Error::Type,
                        "data_member_spec requires reflected type"
                    );
                }
                DataMemberSpec spec{};
                spec.type = tr.type;
                if (raw_call_items.size() == 2)
                {
                    auto opt_n = raw_call_items[1].first;
                    auto ci    = clause_init(tree, opt_n);
                    if (ci.list && ci.expression)
                    {
                        if (auto des = tree.direct(
                                ci.expression,
                                "designated-initializer-list"
                            ))
                        {
                            for (auto cl : tree.collect(
                                     des,
                                     "designated-initializer-clause",
                                     opt_.max_region_nodes
                                 ))
                            {
                                auto dn = tree.direct(cl, "designator"),
                                     vn = tree.direct(
                                         cl,
                                         "brace-or-equal-initializer"
                                     );
                                if (!dn || !vn)
                                {
                                    continue;
                                }
                                auto dts = tree.tokens(dn, 3);
                                if (dts.size() != 2)
                                {
                                    continue;
                                }
                                auto fn = tree.identifier(dts[1]);
                                auto vi = initializer_expression(tree, vn);
                                if (fn == "name" && vi.expression)
                                {
                                    if (auto sl =
                                            direct_string(tree, vi.expression))
                                    {
                                        spec.name = string_data(tree, sl).bytes;
                                    }
                                }
                                else if (fn == "alignment" && vi.expression)
                                {
                                    spec.explicit_alignment =
                                        constant_expression(
                                            tree,
                                            vi.expression,
                                            scope
                                        )
                                            .bits;
                                }
                                else if (
                                    fn == "no_unique_address" && vi.expression
                                )
                                {
                                    spec.no_unique_address =
                                        constant_expression(
                                            tree,
                                            vi.expression,
                                            scope,
                                            true
                                        )
                                            .truth();
                                }
                            }
                        }
                    }
                }
                auto sid = std::uint32_t(data_member_specs_.size() + 1);
                data_member_specs_.push_back(std::move(spec));
                SymbolId syn_sym{scope.owner, 0x71000000u + sid};
                data_member_spec_ids_.emplace(syn_sym.slot, sid - 1);
                EvalExpr out{{types_.meta_info()}};
                out.reflection =
                    Reflection{ReflectKind::Entity, tr.type, syn_sym};
                return out;
            }
            if (kind == NativeMetaSpecial::DefineAggregate)
            {
                if (raw_call_items.size() != 2)
                {
                    fail(Error::Type, "define_aggregate arity");
                }
                auto target = eval_meta(raw_call_items[0].first);
                if (target.kind != ReflectKind::Type)
                {
                    fail(
                        Error::Type,
                        "define_aggregate requires reflected class"
                    );
                }
                auto seq = extract_span(raw_call_items[1].first);
                std::vector<DataMemberSpec> specs;
                for (auto& sr : seq)
                {
                    auto it = sr.symbol
                                  ? data_member_spec_ids_.find(sr.symbol.slot)
                                  : data_member_spec_ids_.end();
                    if (it == data_member_spec_ids_.end())
                    {
                        fail(
                            Error::Type,
                            "define_aggregate expects data_member_spec elements"
                        );
                    }
                    specs.push_back(data_member_specs_.at(it->second));
                }
                auto     mv = define_aggregate(target.type, specs);
                EvalExpr out{{types_.meta_info()}};
                out.reflection =
                    resolve_reflection({.status = Status::Valid, .value = mv});
                return out;
            }
            if (kind == NativeMetaSpecial::CanSubstitute
                || kind == NativeMetaSpecial::Substitute)
            {
                if (raw_call_items.size() != 2)
                {
                    fail(Error::Type, "substitute/can_substitute arity");
                }
                auto tmpl_r = eval_meta(raw_call_items[0].first);
                if (tmpl_r.kind != ReflectKind::Entity || !tmpl_r.symbol)
                {
                    fail(Error::Type, "substitute requires reflected template");
                }
                auto arg_rs = extract_span(raw_call_items[1].first);
                std::vector<templates::Argument> targs;
                for (auto& ar : arg_rs)
                {
                    if (ar.kind == ReflectKind::Type)
                    {
                        targs.push_back(templates::Argument::type_arg(ar.type));
                    }
                    else if (ar.kind == ReflectKind::Entity && ar.symbol)
                    {
                        auto& ad = scopes_.get(ar.symbol);
                        if (ad.constant)
                        {
                            targs.push_back(
                                templates::Argument::value_arg(
                                    types_.unqualify(ad.type),
                                    *ad.constant
                                )
                            );
                        }
                        else if (
                            auto cit =
                                reflected_constants_.find(ar.symbol.slot);
                            cit != reflected_constants_.end()
                        )
                        {
                            if (auto iv =
                                    std::get_if<Integer>(&cit->second.second))
                            {
                                targs.push_back(
                                    templates::Argument::value_arg(
                                        types_.unqualify(cit->second.first),
                                        *iv
                                    )
                                );
                            }
                            else
                            {
                                fail(
                                    Error::Type,
                                    "unsupported constant template argument in "
                                    "substitute"
                                );
                            }
                        }
                        else
                        {
                            fail(
                                Error::Type,
                                "unsupported entity in substitute"
                            );
                        }
                    }
                    else
                    {
                        fail(
                            Error::Type,
                            "unsupported reflection argument in substitute"
                        );
                    }
                }
                TypeId res_t{};
                bool   ok = true;
                try
                {
                    res_t = instantiate_type_arguments(
                        tmpl_r.symbol,
                        std::move(targs)
                    );
                }
                catch (Failure const&)
                {
                    ok = false;
                }
                if (kind == NativeMetaSpecial::CanSubstitute)
                {
                    return {
                        {types_.builtin(Builtin::Bool)},
                        b.integer(Integer::truth(ok))
                    };
                }
                if (!ok)
                {
                    fail(Error::Substitution, "template substitution failed");
                }
                EvalExpr out{{types_.meta_info()}};
                out.reflection = Reflection{ReflectKind::Type, res_t};
                return out;
            }
        }
        std::vector<Expr> args;
        for (auto& v : values)
        {
            args.push_back(v.expr);
        }
        if (adl)
        {
            auto token = name_tokens.front();
            augment_adl(
                r,
                tree.identifier(token),
                tree.get(token).span.range.begin,
                args
            );
        }
        if (r.status != Status::Valid)
        {
            require(r.status, Error::Missing);
        }
        // An injected concrete specialization names its primary for calls;
        // deducing the arguments again permits recursion and other
        // specializations.
        for (auto& id : r.symbols)
        {
            if (auto it = instance_primaries_.find(id);
                it != instance_primaries_.end())
            {
                if (auto ft = function_templates_.find(it->second);
                    ft != function_templates_.end())
                {
                    if (scopes_
                            .existing(
                                ft->second.scope,
                                scopes_.get(it->second).name
                            )
                            .size()
                        > 1)
                    {
                        fail(
                            Error::Unsupported,
                            "recursive constrained overload set needs full "
                            "definition-site lookup"
                        );
                    }
                }
                id = it->second;
            }
        }
        auto is_fn_tmpl = [&](SymbolId id)
        {
            return function_templates_.contains(id)
                   || ast_function_templates_.contains(id);
        };
        auto ast_more_specialized = [&](SymbolId a_sym, SymbolId b_sym) -> bool
        {
            if (!ast_function_templates_.contains(a_sym)
                || !ast_function_templates_.contains(b_sym))
            {
                return false;
            }
            auto& ta         = ast_function_templates_.at(a_sym);
            auto& tb         = ast_function_templates_.at(b_sym);
            auto  can_deduce = [&](AstFunctionTemplate const& pat,
                                   AstFunctionTemplate const& src) -> bool
            {
                try
                {
                    Tree   stree(*graph_, src.file, opt_.max_region_nodes);
                    NodeId sdn = stree.direct(src.syntax, "declarator");
                    if (!sdn)
                    {
                        if (auto sil = stree.direct(
                                src.syntax,
                                "init-declarator-list"
                            ))
                        {
                            auto sitems =
                                stree.collect(sil, "init-declarator", 2);
                            if (!sitems.empty())
                            {
                                sdn = stree.direct(sitems[0], "declarator");
                            }
                        }
                    }
                    if (!sdn)
                    {
                        return false;
                    }
                    auto spqs =
                        stree.collect(sdn, "parameters-and-qualifiers", 4);
                    if (spqs.empty())
                    {
                        return true;
                    }
                    auto spclauses = stree.collect(
                        spqs.front(),
                        "parameter-declaration",
                        opt_.templates.arguments
                    );
                    std::vector<Expr>             synth;
                    std::map<std::string, TypeId> synth_t;
                    for (auto& p : src.params)
                    {
                        if (p.kind == templates::ArgKind::Type)
                        {
                            // Deduction probes also contribute nodes to the
                            // shared graph, even if this candidate loses.
                            auto entity = graph_->create(ast::NodeKind::TypeId);
                            raw_publish(entity, st::Field(st::Facet::SyntaxClosed),
                                        st::Value::boolean(true));
                            auto ut = types_.nominal(TypeKind::Dependent, entity);
                            synth_t[p.name] = ut;
                        }
                    }
                    std::size_t ab_i = 0;
                    for (auto pcl : spclauses)
                    {
                        auto ptoks  = stree.tokens(pcl, 64);
                        bool is_ptr = false, is_const = false, is_lref = false,
                             is_rref = false, has_auto = false;
                        std::string tname;
                        for (auto tk : ptoks)
                        {
                            auto tok = stree.get(tk).token;
                            auto sp  = stree.spelling(tk);
                            if (tok == Token::KwConst)
                            {
                                is_const = true;
                            }
                            else if (tok == Token::KwAuto)
                            {
                                has_auto = true;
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
                                && synth_t.contains(stree.identifier(tk))
                            )
                            {
                                tname = stree.identifier(tk);
                            }
                        }
                        if (tname.empty() && has_auto)
                        {
                            std::string cand = "$ab" + std::to_string(ab_i++);
                            if (synth_t.contains(cand))
                            {
                                tname = cand;
                            }
                        }
                        if (!tname.empty())
                        {
                            TypeId pt = synth_t.at(tname);
                            if (is_const)
                            {
                                pt = types_.qualify(pt, CV::Const);
                            }
                            if (is_ptr)
                            {
                                pt = types_.pointer(pt);
                            }
                            Category cat = (is_lref)   ? Category::LValue
                                           : (is_rref) ? Category::XValue
                                                       : Category::PRValue;
                            synth.push_back({pt, cat});
                        }
                        else
                        {
                            synth.push_back(
                                {types_.builtin(Builtin::Int),
                                 Category::PRValue}
                            );
                        }
                    }
                    (void)deduce_ast_template_args(pat, synth, {});
                    return true;
                }
                catch (...)
                {
                    return false;
                }
            };
            bool b_from_a = can_deduce(tb, ta);
            bool a_from_b = can_deduce(ta, tb);
            if (b_from_a && !a_from_b)
            {
                return true;
            }
            if (a_from_b && !b_from_a)
            {
                return false;
            }
            // Equal type pattern specialization: check constraint subsumption
            std::vector<ConstraintNode> nodes;
            auto norm_ast = [&](
                                AstFunctionTemplate const& t
                            ) -> std::optional<std::uint32_t>
            {
                Tree ftree(*graph_, t.file, opt_.max_region_nodes);
                std::optional<std::uint32_t> root;
                for (auto& p : t.params)
                {
                    if (!p.type_constraint)
                    {
                        continue;
                    }
                    auto cn = ftree.direct(p.type_constraint, "concept-name");
                    if (!cn)
                    {
                        continue;
                    }
                    auto ctok = ftree.simple_identifier(cn);
                    auto cr   = lookup(
                        t.scope,
                        ftree.identifier(ctok),
                        ftree.get(ctok).span.range.begin
                    );
                    if (cr.status == Status::Valid && cr.symbols.size() == 1
                        && concepts_.contains(
                            canonical_concept(cr.symbols.front())
                        ))
                    {
                        auto& c =
                            concepts_.at(canonical_concept(cr.symbols.front()));
                        Tree ctree(
                            *graph_,
                            graph_->info(c.origin).file,
                            opt_.max_region_nodes
                        );
                        auto r = normalize_constraint(
                            ctree,
                            c.expression,
                            c.scope,
                            ctree.identifier(c.parameters[0].token),
                            nodes
                        );
                        root = root ? add_constraint(
                                          nodes,
                                          {ConstraintOp::And, *root, r}
                                      )
                                    : r;
                    }
                }
                std::string pname =
                    t.params.empty() ? std::string{} : t.params[0].name;
                for (auto clause : {t.head_constraint, t.tail_constraint})
                {
                    if (!clause)
                    {
                        continue;
                    }
                    auto r = normalize_constraint(
                        ftree,
                        clause,
                        t.scope,
                        pname,
                        nodes
                    );
                    root = root ? add_constraint(
                                      nodes,
                                      {ConstraintOp::And, *root, r}
                                  )
                                : r;
                }
                return root;
            };
            auto ra = norm_ast(ta), rb = norm_ast(tb);
            if (!ra)
            {
                return false;
            }
            if (!rb)
            {
                return true;
            }
            return constraint_subsumes(nodes, *ra, *rb, opt_.max_region_nodes)
                   && !constraint_subsumes(
                       nodes,
                       *rb,
                       *ra,
                       opt_.max_region_nodes
                   );
        };
        auto resolve_ambiguous_templates =
            [&](
                std::vector<Candidate> const& candidates,
                std::vector<SymbolId> const&  resolved,
                std::vector<SymbolId> const&  primaries
            ) -> std::optional<SymbolId>
        {
            std::vector<std::size_t> viable_idx;
            for (std::size_t ci = 0; ci < candidates.size(); ++ci)
            {
                std::vector<Candidate> one{candidates[ci]};
                one[0].id = 1;
                if (overload_with(
                        types_,
                        one,
                        args,
                        [&](Expr e, TypeId to)
                        {
                            return conversion_sequence(e, to);
                        }
                    ).status
                    == Status::Valid)
                {
                    viable_idx.push_back(ci);
                }
            }
            if (viable_idx.empty())
            {
                return std::nullopt;
            }
            std::size_t best = viable_idx.front();
            for (std::size_t vi = 1; vi < viable_idx.size(); ++vi)
            {
                auto idx = viable_idx[vi];
                if (primaries[idx] && primaries[best]
                    && ast_more_specialized(primaries[idx], primaries[best]))
                {
                    best = idx;
                }
            }
            for (auto idx : viable_idx)
            {
                if (idx == best)
                {
                    continue;
                }
                if (!primaries[best] || !primaries[idx]
                    || !ast_more_specialized(primaries[best], primaries[idx]))
                {
                    return std::nullopt;
                }
            }
            return resolved[best];
        };
        if (r.symbols.size() == 1
            && native_meta_template_specials_.contains(r.symbols.front()))
        {
            auto tsym = r.symbols.front();
            auto kind = native_meta_template_specials_.at(tsym);
            publish(
                name,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(tsym).syntax)
            );
            auto eval_meta_arg = [&](EvalExpr const& ev) -> Reflection
            {
                if (ev.reflection)
                {
                    return *ev.reflection;
                }
                if (ev.reg != vm::invalid)
                {
                    Builder mb = b;
                    auto    r  = evaluate(std::move(mb), ev.reg);
                    return resolve_reflection(r);
                }
                fail(
                    Error::Type,
                    "std.meta operation requires compile-time reflection "
                    "argument"
                );
            };
            if (kind == NativeMetaSpecial::Extract)
            {
                if (explicit_args.size() != 1
                    || explicit_args[0].kind != templates::ArgKind::Type
                    || values.size() != 1)
                {
                    fail(
                        Error::Type,
                        "extract<T>(info) expects 1 type argument and 1 "
                        "reflection argument"
                    );
                }
                auto target_t = explicit_args[0].type;
                auto mr       = eval_meta_arg(values[0]);
                if (mr.kind == ReflectKind::Entity && mr.symbol)
                {
                    if (auto cit = reflected_constants_.find(mr.symbol.slot);
                        cit != reflected_constants_.end())
                    {
                        auto& val = cit->second.second;
                        if (auto iv = std::get_if<Integer>(&val))
                        {
                            auto fmt = types_.representation(target_t);
                            return {
                                {target_t},
                                b.integer(fmt ? iv->cast(fmt->format) : *iv)
                            };
                        }
                        if (auto fv = std::get_if<Floating>(&val))
                        {
                            return {{target_t}, b.floating(*fv)};
                        }
                    }
                    auto& ad = scopes_.get(mr.symbol);
                    if (ad.constant)
                    {
                        auto fmt = types_.representation(target_t);
                        return {
                            {target_t},
                            b.integer(
                                fmt ? ad.constant->cast(fmt->format)
                                    : *ad.constant
                            )
                        };
                    }
                    if (ad.floating_constant)
                    {
                        return {{target_t}, b.floating(*ad.floating_constant)};
                    }
                }
                fail(
                    Error::Type,
                    "extract<T> requires reflected constant or enumerator"
                );
            }
            if (kind == NativeMetaSpecial::ReflectConstant)
            {
                if (values.size() != 1)
                {
                    fail(Error::Type, "reflect_constant arity");
                }
                Builder mb = b;
                auto    ev = evaluate(std::move(mb), value_reg(mb, values[0]));
                if (ev.status != Status::Valid)
                {
                    fail(ev.error, ev.message.c_str());
                }
                SymbolId syn_sym{
                    scope.owner,
                    std::uint32_t(0x72000000u + reflected_constants_.size() + 1)
                };
                reflected_constants_.emplace(
                    syn_sym.slot,
                    std::pair{values[0].expr.type, ev.value}
                );
                EvalExpr out{{types_.meta_info()}};
                out.reflection = Reflection{
                    ReflectKind::Entity,
                    values[0].expr.type,
                    syn_sym
                };
                return out;
            }
            if (kind == NativeMetaSpecial::DefineStaticArray)
            {
                if (values.size() != 1)
                {
                    fail(Error::Type, "define_static_array arity");
                }
                auto& v0 = values[0];
                if (native_info_span_type_
                    && types_.unqualify(v0.expr.type) == native_info_span_type_)
                {
                    std::vector<Reflection> seq;
                    if (v0.object != vm::invalid
                        && b.meta_seq_objects.contains(v0.object))
                    {
                        seq = meta_sequences_.at(
                            b.meta_seq_objects.at(v0.object)
                        );
                    }
                    else if (
                        v0.symbol && constexpr_info_spans_.contains(v0.symbol)
                    )
                    {
                        seq = meta_sequences_.at(
                            constexpr_info_spans_.at(v0.symbol)
                        );
                    }
                    return make_info_span_expr(b, std::move(seq));
                }
                if (v0.object != vm::invalid
                    && init_list_literals_.contains(v0.object))
                {
                    auto elem_t = native_initializer_list_elems_.at(
                        types_.unqualify(v0.expr.type)
                    );
                    auto& vals  = init_list_literals_.at(v0.object);
                    auto  arr_t = types_.array(
                        types_.qualify(elem_t, CV::Const),
                        vals.size()
                    );
                    auto      lay  = object_layout(types_, arr_t);
                    auto      elay = object_layout(types_, elem_t);
                    GlobalVar gv;
                    gv.name = "__static_arr_" + std::to_string(globals_.size());
                    gv.type = arr_t;
                    gv.size = lay.size;
                    gv.align = std::uint32_t(
                        std::max<std::uint64_t>(1, lay.alignment)
                    );
                    gv.read_only        = true;
                    gv.internal_linkage = true;
                    gv.defined          = true;
                    gv.bytes.assign(std::size_t(lay.size), 0);
                    for (std::size_t idx = 0; idx < vals.size(); ++idx)
                    {
                        for (unsigned bi = 0;
                             bi < std::min<std::uint64_t>(8, elay.size);
                             ++bi)
                        {
                            gv.bytes[std::size_t(idx * elay.size + bi)] =
                                std::uint8_t(vals[idx] >> (8u * bi));
                        }
                    }
                    auto gid = std::uint32_t(globals_.size());
                    globals_.push_back(std::move(gv));
                    auto cptr =
                        types_.pointer(types_.qualify(elem_t, CV::Const));
                    return {{cptr}, b.global_addr(gid)};
                }
                auto cstr = types_.pointer(
                    types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                );
                return {{cstr}, value_reg(b, v0)};
            }
            if (kind == NativeMetaSpecial::DefineStaticObject)
            {
                if (values.size() != 1)
                {
                    fail(Error::Type, "define_static_object arity");
                }
                auto    t  = types_.unqualify(values[0].expr.type);
                Builder mb = b;
                auto    ev = evaluate(std::move(mb), value_reg(mb, values[0]));
                if (ev.status != Status::Valid)
                {
                    fail(ev.error, ev.message.c_str());
                }
                auto      lay = object_layout(types_, t);
                GlobalVar gv;
                gv.name = "__static_obj_" + std::to_string(globals_.size());
                gv.type = types_.qualify(t, CV::Const);
                gv.size = lay.size;
                gv.align =
                    std::uint32_t(std::max<std::uint64_t>(1, lay.alignment));
                gv.read_only        = true;
                gv.internal_linkage = true;
                gv.defined          = true;
                gv.bytes.assign(std::size_t(lay.size), 0);
                if (auto iv = std::get_if<Integer>(&ev.value))
                {
                    for (unsigned bi = 0;
                         bi < std::min<std::uint64_t>(8, lay.size);
                         ++bi)
                    {
                        gv.bytes[bi] = std::uint8_t(iv->bits >> (8u * bi));
                    }
                }
                else if (auto fv = std::get_if<Floating>(&ev.value))
                {
                    for (unsigned bi = 0;
                         bi < std::min<std::uint64_t>(8, lay.size);
                         ++bi)
                    {
                        gv.bytes[bi] = std::uint8_t(fv->bits >> (8u * bi));
                    }
                }
                auto gid = std::uint32_t(globals_.size());
                globals_.push_back(std::move(gv));
                return {
                    {types_.pointer(types_.qualify(t, CV::Const))},
                    b.global_addr(gid)
                };
            }
            if (kind == NativeMetaSpecial::DefineStaticString)
            {
                if (values.size() != 1)
                {
                    fail(Error::Type, "define_static_string arity");
                }
                auto cstr = types_.pointer(
                    types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                );
                return {{cstr}, value_reg(b, values[0])};
            }
        }
        bool has_template    = std::ranges::any_of(r.symbols, is_fn_tmpl);
        bool has_nontemplate = std::ranges::any_of(
            r.symbols,
            [&](auto id)
            {
                return !is_fn_tmpl(id);
            }
        );
        auto callee_label = std::string(tree.text(name));
        if (callee_label.empty())
        {
            callee_label = "<call>";
        }
        auto fail_overload = [&](auto const& sel, std::string_view detail)
        {
            if (sel.status == Status::Invalid
                && (sel.error == Error::NoCandidate
                    || sel.error == Error::Ambiguous))
            {
                auto code =
                    sel.error == Error::Ambiguous
                        ? static_cast<std::uint32_t>(
                              diagnostics::ErrorCode::OverloadAmbiguousCall
                          )
                        : static_cast<std::uint32_t>(
                              diagnostics::ErrorCode::OverloadNoViableFunction
                          );
                std::string msg =
                    sel.error == Error::Ambiguous
                        ? "ambiguous call to '" + callee_label + "'"
                        : "no matching function for call to '" + callee_label
                              + "'";
                if (!detail.empty())
                {
                    msg += " (" + std::string(detail) + ")";
                }
                fail_diag(sel.error, code, msg, to_diag_span(tree, n));
            }
            require(sel.status, sel.error);
        };
        auto collect_tmpls = [&](std::span<SymbolId const>    syms,
                                 std::vector<Candidate>&      candidates,
                                 std::vector<SymbolId>&       resolved,
                                 std::vector<SymbolId>&       primaries,
                                 std::string&                 last_failure,
                                 std::vector<DiagTraceEntry>& best_trace)
        {
            auto outer_trace = last_unwind_trace_;
            for (auto tsym : syms)
            {
                last_unwind_trace_.clear();
                try
                {
                    auto inst = instantiate_function(tsym, args, explicit_args);
                    auto& t   = types_.get(scopes_.get(inst).type);
                    resolved.push_back(inst);
                    primaries.push_back(
                        ast_function_templates_.contains(tsym) ? tsym
                                                               : SymbolId{}
                    );
                    candidates.push_back(
                        {.id          = resolved.size(),
                         .parameters  = t.parameters,
                         .constraints = Status::Valid,
                         .variadic    = t.variadic,
                         .templated   = true,
                         .defaults    = 0}
                    );
                }
                catch (Failure const& f)
                {
                    if (last_failure.empty()
                        || (best_trace.size() <= 1
                            && f.code() != Error::NoCandidate)
                        || last_unwind_trace_.size() > best_trace.size())
                    {
                        last_failure = f.what();
                        best_trace   = last_unwind_trace_;
                    }
                }
            }
            last_unwind_trace_ = std::move(outer_trace);
        };
        SymbolId id{};
        if (has_template && !has_nontemplate)
        {
            if (r.symbols.size() == 1)
            {
                id = instantiate_function(
                    r.symbols.front(),
                    args,
                    std::move(explicit_args)
                );
            }
            else if (
                std::ranges::all_of(
                    r.symbols,
                    [&](auto s)
                    {
                        return function_templates_.contains(s);
                    }
                )
            )
            {
                auto selected =
                    select_constrained_overload(r.symbols, args, explicit_args);
                id = instantiate_function(
                    selected,
                    args,
                    std::move(explicit_args)
                );
            }
            else
            {
                // Multiple AST/mixed function template overloads: try
                // instantiating viable candidates
                std::vector<Candidate>      candidates;
                std::vector<SymbolId>       resolved;
                std::vector<SymbolId>       primaries;
                std::string                 last_failure;
                std::vector<DiagTraceEntry> best_trace;
                collect_tmpls(
                    r.symbols,
                    candidates,
                    resolved,
                    primaries,
                    last_failure,
                    best_trace
                );
                auto selected = overload_with(
                    types_,
                    candidates,
                    args,
                    [&](Expr e, TypeId to)
                    {
                        return conversion_sequence(e, to);
                    }
                );
                if (selected.status != Status::Valid
                    && selected.error == Error::Ambiguous)
                {
                    if (auto po = resolve_ambiguous_templates(
                            candidates,
                            resolved,
                            primaries
                        ))
                    {
                        id = *po;
                    }
                    else
                    {
                        fail_overload(selected, last_failure);
                    }
                }
                else
                {
                    if (selected.status != Status::Valid)
                    {
                        if (!best_trace.empty())
                        {
                            last_unwind_trace_ = std::move(best_trace);
                        }
                        fail_overload(selected, last_failure);
                    }
                    id = resolved.at(selected.candidate - 1);
                }
            }
        }
        else if (has_template && has_nontemplate)
        {
            // Mixed template + non-template overload set: rank all viable
            // non-template candidates alongside instantiated template
            // candidates with C++ non-template tie-breaker.
            std::vector<Candidate> candidates;
            std::vector<SymbolId>  resolved;
            std::vector<SymbolId>  primaries;
            if (explicit_id.empty())
            {
                for (auto sym : r.symbols)
                {
                    if (is_fn_tmpl(sym))
                    {
                        continue;
                    }
                    auto& x = scopes_.get(sym);
                    if (x.kind != NameKind::Function)
                    {
                        continue;
                    }
                    auto&       t     = types_.get(x.type);
                    auto        df    = function_defaults_.find(sym);
                    auto        dfe   = function_default_exprs_.find(sym);
                    std::size_t count = 0;
                    if (dfe != function_default_exprs_.end())
                    {
                        count = std::size_t(
                            std::ranges::count_if(
                                dfe->second,
                                [](auto const& p)
                                {
                                    return bool(p.first);
                                }
                            )
                        );
                    }
                    else if (df != function_defaults_.end())
                    {
                        count = std::size_t(
                            std::ranges::count_if(
                                df->second,
                                [](auto const& x)
                                {
                                    return bool(x);
                                }
                            )
                        );
                    }
                    resolved.push_back(sym);
                    primaries.push_back({});
                    candidates.push_back(
                        {.id          = resolved.size(),
                         .parameters  = t.parameters,
                         .constraints = Status::Valid,
                         .variadic    = t.variadic,
                         .templated   = false,
                         .defaults    = count}
                    );
                }
            }
            std::vector<SymbolId> tmpls;
            for (auto sym : r.symbols)
            {
                if (is_fn_tmpl(sym))
                {
                    tmpls.push_back(sym);
                }
            }
            std::string                 last_failure;
            std::vector<DiagTraceEntry> best_trace;
            collect_tmpls(
                tmpls,
                candidates,
                resolved,
                primaries,
                last_failure,
                best_trace
            );
            auto selected = overload_with(
                types_,
                candidates,
                args,
                [&](Expr e, TypeId to)
                {
                    return conversion_sequence(e, to);
                }
            );
            if (selected.status != Status::Valid
                && selected.error == Error::Ambiguous)
            {
                if (auto po = resolve_ambiguous_templates(
                        candidates,
                        resolved,
                        primaries
                    ))
                {
                    id = *po;
                }
                else
                {
                    fail_overload(selected, last_failure);
                }
            }
            else
            {
                if (selected.status != Status::Valid)
                {
                    if (!best_trace.empty())
                    {
                        last_unwind_trace_ = std::move(best_trace);
                    }
                    fail_overload(selected, last_failure);
                }
                id = resolved.at(selected.candidate - 1);
            }
        }
        else
        {
            if (trailing_tid)
            {
                fail(
                    Error::Type,
                    "template-id does not denote a function template"
                );
            }
            if (r.symbols.size() == 1
                && scopes_.get(r.symbols.front()).kind == NameKind::Variable)
            {
                auto  raw_t = scopes_.get(r.symbols.front()).type;
                auto  vt    = decay(types_, raw_t);
                auto& pt    = types_.get(vt);
                if ((pt.kind == TypeKind::Pointer
                     && types_.get(pt.element).kind == TypeKind::Function)
                    || is_callable_record(raw_t))
                {
                    return eval_indirect(name_expression(tree, name, scope, b));
                }
            }
            std::vector<Candidate> candidates;
            for (auto id : r.symbols)
            {
                auto& x = scopes_.get(id);
                if (x.kind != NameKind::Function)
                {
                    fail(
                        Error::Unsupported,
                        "callable objects/function pointers require additional "
                        "rules"
                    );
                }
                auto&       t     = types_.get(x.type);
                auto        df    = function_defaults_.find(id);
                auto        dfe   = function_default_exprs_.find(id);
                std::size_t count = 0;
                if (dfe != function_default_exprs_.end())
                {
                    count = std::size_t(
                        std::ranges::count_if(
                            dfe->second,
                            [](auto const& p)
                            {
                                return bool(p.first);
                            }
                        )
                    );
                }
                else if (df != function_defaults_.end())
                {
                    count = std::size_t(
                        std::ranges::count_if(
                            df->second,
                            [](auto const& x)
                            {
                                return bool(x);
                            }
                        )
                    );
                }
                candidates.push_back(
                    {.id          = id.slot,
                     .parameters  = t.parameters,
                     .constraints = Status::Valid,
                     .variadic    = t.variadic,
                     .defaults    = count}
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
                fail_overload(selected, {});
            }
            id = *std::ranges::find_if(
                r.symbols,
                [&](auto v)
                {
                    return v.slot == selected.candidate;
                }
            );
        }
        if (deleted_functions_.contains(id))
        {
            fail(Error::Deleted, "call to deleted function");
        }
        auto& decl = scopes_.get(id);
        auto& f    = types_.get(decl.type);
        if ((!f.variadic && values.size() > f.parameters.size())
            || (f.variadic && values.size() < f.parameters.size()))
        {
            fail(Error::Unsupported, "unsupported call arity");
        }
        if (values.size() < f.parameters.size())
        {
            auto df  = function_defaults_.find(id);
            auto dfe = function_default_exprs_.find(id);
            while (values.size() < f.parameters.size())
            {
                auto i = values.size();
                if (df != function_defaults_.end() && i < df->second.size()
                    && df->second[i])
                {
                    auto& def = *df->second[i];
                    auto  reg = std::holds_alternative<Integer>(def)
                                    ? b.integer(std::get<Integer>(def))
                                    : b.floating(std::get<Floating>(def));
                    append(EvalExpr{{f.parameters[i]}, reg});
                }
                else if (
                    dfe != function_default_exprs_.end()
                    && i < dfe->second.size() && dfe->second[i].first
                )
                {
                    auto [dnode, dscope] = dfe->second[i];
                    SuppressPublish sp_guard(*this);
                    Tree            dtree(
                        *graph_,
                        graph_->info(dnode).file,
                        opt_.max_region_nodes
                    );
                    append(expression(dtree, dnode, dscope, b));
                }
                else
                {
                    fail(Error::Type, "missing default argument");
                }
            }
        }
        if (auto sp = native_meta_specials_.find(id);
            sp != native_meta_specials_.end())
        {
            publish(
                name,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
            auto eval_meta_arg = [&](EvalExpr const& ev) -> Reflection
            {
                if (ev.reflection)
                {
                    return *ev.reflection;
                }
                if (ev.reg != vm::invalid)
                {
                    Builder mb = b;
                    auto    r  = evaluate(std::move(mb), ev.reg);
                    return resolve_reflection(r);
                }
                fail(
                    Error::Type,
                    "std.meta operation requires compile-time reflection "
                    "argument"
                );
            };
            switch (sp->second)
            {
                case NativeMetaSpecial::IdentifierOf:
                case NativeMetaSpecial::DisplayStringOf:
                {
                    if (values.size() != 1)
                    {
                        fail(
                            Error::Type,
                            "identifier_of/display_string_of arity"
                        );
                    }
                    auto r    = eval_meta_arg(values[0]);
                    auto text = reflection_identifier(r);
                    if (text.empty()
                        && sp->second == NativeMetaSpecial::DisplayStringOf)
                    {
                        text = canonical_type_key(r.type);
                    }
                    if (text.empty())
                    {
                        fail(Error::Type, "reflected entity has no identifier");
                    }
                    auto cstr = types_.pointer(
                        types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                    );
                    return {{cstr}, static_string(b, Builtin::Char, text)};
                }
                case NativeMetaSpecial::OffsetOfRecord:
                {
                    if (values.size() != 1)
                    {
                        fail(Error::Type, "offset_of arity");
                    }
                    auto r = eval_meta_arg(values[0]);
                    auto res =
                        query(vm::MetaQuery::OffsetOf, intern_reflection(r));
                    auto bytes_v = std::get<Integer>(res).bits;
                    auto obj = temporary_object(b, native_member_offset_type_);
                    auto ll_fmt =
                        types_.integral(types_.builtin(Builtin::LongLong))
                            ->format;
                    auto& o   = b.objects.at(obj);
                    auto  fp0 = b.reg();
                    b.emit(
                        {.op  = vm::Op::Project,
                         .dst = fp0,
                         .a   = o.address,
                         .aux = 0}
                    );
                    b.emit(
                        {.op = vm::Op::Store,
                         .a  = fp0,
                         .b  = b.integer(Integer::make(ll_fmt, bytes_v))}
                    );
                    auto fp1 = b.reg();
                    b.emit(
                        {.op  = vm::Op::Project,
                         .dst = fp1,
                         .a   = o.address,
                         .aux = 1}
                    );
                    b.emit(
                        {.op = vm::Op::Store,
                         .a  = fp1,
                         .b  = b.integer(Integer::make(ll_fmt, 0))}
                    );
                    b.temporaries.push_back(obj);
                    auto x = object_expr(
                        b,
                        obj,
                        native_member_offset_type_,
                        Category::PRValue
                    );
                    x.temporary_root = obj;
                    return x;
                }
                case NativeMetaSpecial::AccessContextUnchecked:
                case NativeMetaSpecial::AccessContextCurrent:
                case NativeMetaSpecial::AccessContextUnprivileged:
                case NativeMetaSpecial::AccessContextVia:
                {
                    std::uint64_t mode =
                        sp->second == NativeMetaSpecial::AccessContextUnchecked
                            ? 2u
                        : sp->second == NativeMetaSpecial::AccessContextCurrent
                            ? 1u
                        : sp->second == NativeMetaSpecial::AccessContextVia
                            ? 3u
                            : 0u;
                    auto obj = temporary_object(b, native_access_context_type_);
                    auto& o  = b.objects.at(obj);
                    if (!o.children.empty()
                        && types_.integral(b.objects.at(o.children[0]).type))
                    {
                        auto fp = b.reg();
                        b.emit(
                            {.op  = vm::Op::Project,
                             .dst = fp,
                             .a   = o.address,
                             .aux = 0}
                        );
                        b.emit(
                            {.op = vm::Op::Store,
                             .a  = fp,
                             .b  = b.integer(
                                 Integer::make(
                                     types_
                                         .integral(
                                             types_.builtin(Builtin::UInt)
                                         )
                                         ->format,
                                     mode
                                 )
                             )}
                        );
                    }
                    for (std::size_t ci = 0; ci < o.children.size(); ++ci)
                    {
                        auto cid = o.children[ci];
                        if (types_.get(b.objects.at(cid).type).kind
                            == TypeKind::MetaInfo)
                        {
                            if (sp->second
                                    == NativeMetaSpecial::AccessContextVia
                                && ci == 1 && values.size() == 1)
                            {
                                initialize_leaf(b, cid, values[0]);
                            }
                            else
                            {
                                initialize_leaf(
                                    b,
                                    cid,
                                    {{types_.meta_info()},
                                     zero_value(b, types_.meta_info())}
                                );
                            }
                        }
                    }
                    b.meta_seq_objects.emplace(obj, std::uint32_t(mode));
                    b.temporaries.push_back(obj);
                    auto x = object_expr(
                        b,
                        obj,
                        native_access_context_type_,
                        Category::PRValue
                    );
                    x.temporary_root = obj;
                    if (sp->second == NativeMetaSpecial::AccessContextVia
                        && values.size() == 1)
                    {
                        x.reflection = eval_meta_arg(values[0]);
                    }
                    return x;
                }
                case NativeMetaSpecial::IsAccessible:
                {
                    if (values.size() != 2)
                    {
                        fail(Error::Type, "is_accessible arity");
                    }
                    auto          r = eval_meta_arg(values[0]);
                    AccessContext ctx{};
                    ctx.current_scope = scope;
                    if (values[1].object != vm::invalid)
                    {
                        if (auto mit =
                                b.meta_seq_objects.find(values[1].object);
                            mit != b.meta_seq_objects.end())
                        {
                            if (mit->second == 2)
                            {
                                ctx.mode = AccessMode::Unchecked;
                            }
                            else if (mit->second == 1)
                            {
                                ctx.mode = AccessMode::Current;
                            }
                            else if (mit->second == 3)
                            {
                                ctx.mode = AccessMode::Via;
                                if (values[1].reflection
                                    && values[1].reflection->kind
                                           == ReflectKind::Type)
                                {
                                    ctx.via_class = values[1].reflection->type;
                                }
                            }
                        }
                        else
                        {
                            auto& o = b.objects.at(values[1].object);
                            if (!o.children.empty()
                                && types_.integral(
                                    b.objects.at(o.children[0]).type
                                ))
                            {
                                auto fp = b.reg();
                                b.emit(
                                    {.op  = vm::Op::Project,
                                     .dst = fp,
                                     .a   = o.address,
                                     .aux = 0}
                                );
                                auto lv = b.reg();
                                b.emit(
                                    {.op = vm::Op::Load, .dst = lv, .a = fp}
                                );
                                Builder mb = b;
                                auto    ev = evaluate(std::move(mb), lv);
                                if (ev.status == Status::Valid)
                                {
                                    if (auto iv =
                                            std::get_if<Integer>(&ev.value))
                                    {
                                        if (iv->bits == 2)
                                        {
                                            ctx.mode = AccessMode::Unchecked;
                                        }
                                        else if (iv->bits == 1)
                                        {
                                            ctx.mode = AccessMode::Current;
                                        }
                                        else if (iv->bits == 3)
                                        {
                                            ctx.mode = AccessMode::Via;
                                            if (values[1].reflection
                                                && values[1].reflection->kind
                                                       == ReflectKind::Type)
                                            {
                                                ctx.via_class =
                                                    values[1].reflection->type;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    return {
                        {types_.builtin(Builtin::Bool)},
                        b.integer(
                            Integer::truth(is_accessible_reflection(r, ctx))
                        )
                    };
                }
                case NativeMetaSpecial::MembersOf:
                case NativeMetaSpecial::NonstaticDataMembersOf:
                case NativeMetaSpecial::StaticDataMembersOf:
                case NativeMetaSpecial::BasesOf:
                case NativeMetaSpecial::EnumeratorsOf:
                case NativeMetaSpecial::MemberFunctionsOf:
                case NativeMetaSpecial::TemplateArgumentsOf:
                case NativeMetaSpecial::ParametersOf:
                case NativeMetaSpecial::AnnotationsOf:
                {
                    if (values.empty() || values.size() > 2)
                    {
                        fail(Error::Type, "std.meta sequence query arity");
                    }
                    auto          r = eval_meta_arg(values[0]);
                    AccessContext ctx{};
                    ctx.mode          = AccessMode::Current;
                    ctx.current_scope = scope;
                    if (values.size() == 2 && values[1].object != vm::invalid)
                    {
                        if (auto mit =
                                b.meta_seq_objects.find(values[1].object);
                            mit != b.meta_seq_objects.end())
                        {
                            if (mit->second == 2)
                            {
                                ctx.mode = AccessMode::Unchecked;
                            }
                            else if (mit->second == 1)
                            {
                                ctx.mode = AccessMode::Current;
                            }
                            else if (mit->second == 3)
                            {
                                ctx.mode = AccessMode::Via;
                                if (values[1].reflection
                                    && values[1].reflection->kind
                                           == ReflectKind::Type)
                                {
                                    ctx.via_class = values[1].reflection->type;
                                }
                            }
                            else
                            {
                                ctx.mode = AccessMode::Unprivileged;
                            }
                        }
                    }
                    return make_info_span_expr(
                        b,
                        collect_meta_sequence_internal(r, sp->second, ctx)
                    );
                }
                case NativeMetaSpecial::DefineStaticArray:
                {
                    if (values.size() != 1)
                    {
                        fail(Error::Type, "define_static_array arity");
                    }
                    if (native_info_span_type_
                        && types_.unqualify(values[0].expr.type)
                               == native_info_span_type_)
                    {
                        std::vector<Reflection> seq;
                        if (values[0].object != vm::invalid
                            && b.meta_seq_objects.contains(values[0].object))
                        {
                            seq = meta_sequences_.at(
                                b.meta_seq_objects.at(values[0].object)
                            );
                        }
                        else if (
                            values[0].symbol
                            && constexpr_info_spans_.contains(values[0].symbol)
                        )
                        {
                            seq = meta_sequences_.at(
                                constexpr_info_spans_.at(values[0].symbol)
                            );
                        }
                        return make_info_span_expr(b, std::move(seq));
                    }
                    auto cstr = types_.pointer(
                        types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                    );
                    return {{cstr}, value_reg(b, values[0])};
                }
                default:
                    fail(
                        Error::Unsupported,
                        "std.meta sequence/synthesis function must be used in "
                        "expansion statement or host API"
                    );
            }
        }
        bool required = immediate_functions_.contains(id);
        if (!b.immediate_context && (required || preferred_functions_.contains(id))
            && !native_meta_functions_.contains(id)
            && (types_.arithmetic(f.element) || types_.get(f.element).kind == TypeKind::Enum
                || types_.is_void(f.element)
                || foldable_record(f.element)))
        {
            // Evaluate the call in isolation. Caller locals have no address
            // in this builder, so a runtime argument cannot become a constant.
            try
            {
                SuppressPublish guard(*this);
                Builder cb(opt_.lowering);
                cb.immediate_context = true;
                FullExpression full(*this, cb);
                auto result = call(tree, n, scope, cb);
                if (types_.record(f.element))
                {
                    auto fields = record_constants(cb, result.object, full);
                    if (!fields.empty())
                    {
                        auto target = temporary_object(b, f.element);
                        store_constants(b, target, fields);
                        arm_destructor(b, target);
                        b.temporaries.push_back(target);
                        auto value = object_expr(b, target, f.element, Category::PRValue);
                        value.temporary_root = target;
                        return value;
                    }
                }
                else
                {
                    auto reg = types_.is_void(f.element)
                        ? cb.integer(Integer::truth(true)) : value_reg(cb, result);
                    full.finish();
                    auto ev = evaluate(std::move(cb), reg);
                    if (ev.status == Status::Valid)
                    {
                        if (types_.is_void(f.element)) return {{f.element}};
                        if (auto val = std::get_if<Integer>(&ev.value))
                            return {{result.expr.type}, b.integer(*val)};
                        if (auto val = std::get_if<Floating>(&ev.value))
                            return {{result.expr.type}, b.floating(*val)};
                    }
                }
                if (required)
                    fail(Error::NonConstant, "consteval call requires constant arguments and result");
            }
            catch (Failure const& failure)
            {
                if (required || (failure.code() != Error::NonConstant
                                 && failure.code() != Error::Unsupported))
                    throw;
            }
        }
        if (required && !b.immediate_context)
        {
            auto intrinsic = native_meta_functions_.find(id);
            if (intrinsic == native_meta_functions_.end() || values.size() != 1
                || !values.front().reflection
                || values.front().reg != vm::invalid)
            {
                fail(
                    Error::Unsupported,
                    "source consteval invocation context lowering not complete"
                );
            }
            auto result = query(
                intrinsic->second,
                intern_reflection(*values.front().reflection)
            );
            publish(
                name,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
            if (vm::meta_result(intrinsic->second))
            {
                EvalExpr out{{types_.meta_info()}};
                out.reflection = resolve_reflection(
                    {.status = Status::Valid, .value = result}
                );
                return out;
            }
            if (vm::meta_size_result(intrinsic->second))
            {
                return {{size_type()}, b.integer(std::get<Integer>(result))};
            }
            return {
                {types_.builtin(Builtin::Bool)},
                b.integer(std::get<Integer>(result))
            };
        }
        std::vector<std::uint32_t> converted_args;
        std::vector<std::uint32_t> copies;
        std::uint32_t              shift           = 0;
        std::size_t                temporary_shift = 0;
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            auto begin      = b.pc();
            auto temp_begin = b.temporaries.size();
            auto param =
                i < f.parameters.size()
                    ? f.parameters[i]
                    : (
                          [&]()
                          {
                              auto d = decay(types_, values[i].expr.type);
                              if (types_.get(d).kind == TypeKind::Builtin
                                  && types_.get(d).builtin == Builtin::Float)
                              {
                                  return types_.builtin(Builtin::Double);
                              }
                              if (types_.integral(d) || types_.unscoped_enum(d))
                              {
                                  return types_.promote(d);
                              }
                              return d;
                          }()
                      );
            auto&         x = values[i];
            std::uint32_t reg;
            if (types_.get(param).kind == TypeKind::Record)
            {
                auto c = conversion_sequence(x.expr, param);
                require(c.status, Error::Conversion);
                auto rid = c.rank == ConversionRank::UserDefined
                               ? materialize_converting_record(b, x, param)
                               : record_source(b, x, param);
                if (rid == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "by-value record requires addressable source"
                    );
                }
                if (i + 1 < values.size())
                {
                    auto copy = temporary_object(b, param);
                    copy_initialize_aggregate(b, copy, rid);
                    copies.push_back(copy);
                    rid = copy;
                }
                reg = b.objects.at(rid).address;
            }
            else
            {
                reg = converted(b, x, param);
            }
            auto saved = b.reg();
            b.move(saved, reg);
            converted_args.push_back(saved);
            auto count = b.pc() - begin;
            b.relocate_tail(begin, argument_ends[i] + shift);
            shift += count;
            auto temp_count = b.temporaries.size() - temp_begin;
            auto temp_at    = temporary_ends[i] + temporary_shift;
            if (temp_at > temp_begin)
            {
                fail(Error::Conflict, "invalid temporary ordering");
            }
            std::rotate(
                b.temporaries.begin() + temp_at,
                b.temporaries.begin() + temp_begin,
                b.temporaries.end()
            );
            temporary_shift += temp_count;
        }
        bool returns_record = !types_.reference(f.element)
                              && types_.get(f.element).kind == TypeKind::Record;
        std::uint32_t sret_obj = vm::invalid;
        if (returns_record)
        {
            sret_obj = temporary_object(b, f.element);
            converted_args.push_back(b.objects.at(sret_obj).address);
        }
        auto base = b.reg();
        if (!converted_args.empty())
        {
            for (std::size_t i = 1; i < converted_args.size(); ++i)
            {
                (void)b.reg();
            }
            for (std::size_t i = 0; i < converted_args.size(); ++i)
            {
                b.move(base + std::uint32_t(i), converted_args[i]);
            }
        }
        auto dst   = b.reg();
        auto index = function_ids_.find(id);
        if (index == function_ids_.end())
        {
            fail(Error::Conflict, "missing callee function slot");
        }
        b.emit(
            {.op = vm::Op::Call, .dst = dst, .a = base, .aux = index->second}
        );
        b.calls = true;
        b.may_throw |= !f.noexcept_;
        for (auto it = copies.rbegin(); it != copies.rend(); ++it)
        {
            destroy_projection(b, *it);
        }
        publish(
            name,
            st::Field(st::Facet::Binding),
            st::Value::node(decl.syntax)
        );
        auto type     = types_.remove_reference(f.element);
        auto category = types_.reference(f.element)
                            ? types_.get(f.element).kind == TypeKind::LReference
                                  ? Category::LValue
                                  : Category::XValue
                            : Category::PRValue;
        if (returns_record)
        {
            arm_destructor(b, sret_obj);
            b.temporaries.push_back(sret_obj);
            auto res = object_expr(b, sret_obj, f.element, Category::PRValue);
            res.temporary_root = sret_obj;
            return res;
        }
        if (types_.reference(f.element))
        {
            if (types_.record(type))
            {
                return object_expr(
                    b,
                    project_object(b, type, dst),
                    type,
                    category
                );
            }
            return {{type, category}, vm::invalid, {}, dst};
        }
        return {{type, category}, dst};
    }

    vm::Evaluation Session::evaluate_program(Builder b)
    {
        auto has_fn_ref = [](vm::Function const& fn)
        {
            return std::ranges::any_of(
                fn.code,
                [](vm::Instruction const& ins)
                {
                    return ins.op == vm::Op::Call || ins.op == vm::Op::FuncAddr
                           || ins.op == vm::Op::ArmCleanup;
                }
            );
        };
        auto                      calls = b.calls;
        auto                      entry = std::move(b).finish();
        std::vector<vm::Function> fs;
        if (calls || has_fn_ref(entry))
        {
            if (virtual_dispatch_dirty_)
            {
                build_dispatch_thunks(functions_);
                virtual_dispatch_dirty_ = false;
            }
            std::unordered_map<std::uint32_t, std::uint32_t> remap;
            std::vector<std::uint32_t>                       queue;
            auto enqueue = [&](std::uint32_t orig_id) -> std::uint32_t
            {
                if (orig_id >= functions_.size())
                {
                    fail(Error::InvalidBytecode, "unknown callee");
                }
                auto [it, inserted] =
                    remap.emplace(orig_id, std::uint32_t(queue.size()));
                if (inserted)
                {
                    queue.push_back(orig_id);
                }
                return it->second;
            };
            auto scan_and_remap = [&](vm::Function& fn)
            {
                for (auto& ins : fn.code)
                {
                    if (ins.op == vm::Op::Call || ins.op == vm::Op::FuncAddr
                        || ins.op == vm::Op::ArmCleanup)
                    {
                        ins.aux = enqueue(ins.aux);
                    }
                }
            };
            scan_and_remap(entry);
            fs.reserve(queue.size() + 1);
            for (std::size_t qi = 0; qi < queue.size(); ++qi)
            {
                fs.push_back(functions_[queue[qi]]);
                scan_and_remap(fs.back());
            }
        }
        if (fs.size() >= opt_.vm.functions)
        {
            fail(Error::Budget, "constant program function budget");
        }
        auto id = std::uint32_t(fs.size());
        fs.push_back(std::move(entry));
        auto program = vm::Program(std::move(fs), opt_.vm);
        auto r       = computations_->evaluate(
            computations_->intern(program),
            id,
            {},
            {.profile = profile_key(graph_->profile())},
            opt_.vm,
            stop_,
            program.requires_meta_queries(id)
                ? static_cast<vm::MetaQueries*>(this)
                : nullptr
        );
        ++stats_.constant_evaluations;
        stats_.vm_steps += std::min(
            r.steps,
            std::numeric_limits<std::uint64_t>::max() - stats_.vm_steps
        );
        return r;
    }

    Integer Session::constant_expression(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    contextual
    )
    {
        Builder b(opt_.lowering);
        b.immediate_context = true;
        FullExpression full(*this, b);
        auto           x = expression(tree, n, scope, b);
        if (types_.get(x.expr.type).kind == TypeKind::Enum
            && !types_.unscoped_enum(x.expr.type))
        {
            fail(Error::Type, "scoped enum is not implicitly integral");
        }
        auto reg = contextual && types_.record(x.expr.type)
                       ? converted(b, x, types_.builtin(Builtin::Bool), true)
                       : value_reg(b, x);
        full.finish();
        auto r = evaluate(std::move(b), reg);
        if (r.status != Status::Valid)
        {
            fail(r.error, r.message.c_str());
        }
        if (contextual)
        {
            if (auto f = std::get_if<Floating>(&r.value))
            {
                publish_floating(n, *f);
                return Integer::truth(f->truth());
            }
        }
        auto v = std::get_if<Integer>(&r.value);
        if (!v)
        {
            fail(
                Error::Unsupported,
                "constant expression is not an integral value"
            );
        }
        publish_integer(n, *v);
        return *v;
    }

    std::optional<TypeId> Session::deduce_class_template_type(
        Tree&       tree,
        SymbolId    sym,
        ScopeId     scope,
        Init const& init
    )
    {
        sym = canonical_type_template(sym);
        if (!record_templates_.contains(sym)
            && !ast_class_templates_.contains(sym))
        {
            return std::nullopt;
        }
        std::vector<Expr> args;
        Builder           probe(opt_.lowering);
        auto              push_expr = [&](NodeId e)
        {
            if (!e)
            {
                return;
            }
            auto x = expression(tree, e, scope, probe);
            args.push_back(x.expr);
        };
        auto init_expr = tree.unwrap_optional(init.expression);
        if (init_expr)
        {
            if (init.list)
            {
                for (auto item : list_elements(tree, init_expr))
                {
                    auto v = clause_init(tree, item);
                    if (v.list || !v.expression)
                    {
                        return std::nullopt;
                    }
                    push_expr(v.expression);
                }
            }
            else if (init.paren)
            {
                if (tree.get(init_expr).symbol == "expression-list")
                {
                    if (auto il = tree.direct(init_expr, "initializer-list"))
                    {
                        for (auto [a, ex] : argument_items(
                                 tree,
                                 il,
                                 "initializer-list",
                                 "initializer-clause"
                             ))
                        {
                            if (ex)
                            {
                                return std::nullopt;
                            }
                            push_expr(a);
                        }
                    }
                    else
                    {
                        for (auto a : tree.collect(
                                 init_expr,
                                 "initializer-clause",
                                 opt_.templates.arguments
                             ))
                        {
                            push_expr(a);
                        }
                    }
                }
                else
                {
                    push_expr(init_expr);
                }
            }
            else
            {
                push_expr(init_expr);
            }
        }
        if (auto found = deduction_guides_.find(sym);
            found != deduction_guides_.end() && !found->second.empty())
        {
            std::vector<Candidate> candidates;
            auto&                  guides = found->second;
            for (std::size_t i = 0; i < guides.size(); ++i)
            {
                candidates.push_back({i + 1, guides[i].parameters});
            }
            auto choice = overload(types_, candidates, args);
            if (choice.status == Status::Valid)
            {
                auto& guide = guides.at(choice.candidate - 1);
                return instantiate_type_arguments(sym, guide.result);
            }
        }
        if (auto afound = ast_deduction_guides_.find(sym);
            afound != ast_deduction_guides_.end() && !afound->second.empty())
        {
            for (auto& g : afound->second)
            {
                try
                {
                    AstFunctionTemplate ft{
                        g.origin,
                        g.guide_node,
                        NodeId{},
                        g.head_constraint,
                        g.tail_constraint,
                        g.scope,
                        g.file,
                        g.params
                    };
                    auto targs = deduce_ast_template_args(ft, args, {});
                    Tree gtree(*graph_, g.file, opt_.max_region_nodes);
                    auto inner = scopes_.create(g.file, g.scope);

                    struct CloseGInner
                    {
                        Scopes& s;
                        ScopeId id;

                        ~CloseGInner()
                        {
                            s.close(id);
                        }
                    } close_g{scopes_, inner};

                    BoundTypes               bound(*this);
                    PackBindings             pack_bindings(*this);
                    TypeTemplateBindings     ttb(*this);
                    VariableTemplateBindings vtb(*this);
                    ConceptBindings          cb(*this);
                    bool has_pack = !g.params.empty() && g.params.back().pack;
                    std::size_t fixed = g.params.size() - std::size_t(has_pack);
                    for (std::size_t i = 0; i < fixed; ++i)
                    {
                        bind_ast_template_arg(
                            inner,
                            g.params[i],
                            targs[i],
                            g.file,
                            bound,
                            ttb,
                            vtb,
                            cb
                        );
                    }
                    if (has_pack)
                    {
                        auto& p = g.params.back();
                        auto  dep =
                            p.kind == templates::ArgKind::Type
                                ? types_.nominal(TypeKind::Dependent, p.syntax)
                                : types_.builtin(Builtin::ULongLong);
                        auto psym = scopes_.declare(
                            inner,
                            {p.name,
                             p.kind == templates::ArgKind::Type
                                 ? NameKind::Type
                                 : NameKind::Variable,
                             dep,
                             annotation_node(p.syntax),
                             g.file,
                             0}
                        );
                        pack_bindings.add(
                            psym,
                            std::span<templates::Argument const>(targs).subspan(
                                fixed
                            )
                        );
                    }
                    if (g.head_constraint
                        && !satisfies_constraint(
                            gtree,
                            g.head_constraint,
                            inner
                        ))
                    {
                        continue;
                    }
                    if (g.tail_constraint
                        && !satisfies_constraint(
                            gtree,
                            g.tail_constraint,
                            inner
                        ))
                    {
                        continue;
                    }
                    return instantiate_type(gtree, g.result_id, inner);
                }
                catch (Failure const&)
                {}
            }
        }
        if (ast_class_templates_.contains(sym))
        {
            auto& tmpl = ast_class_templates_.at(sym);
            Tree  ttree(*graph_, tmpl.file, opt_.max_region_nodes);
            if (!tmpl.record_node || tmpl.params.empty())
            {
                return std::nullopt;
            }
            bool        has_pack = tmpl.params.back().pack;
            std::size_t fixed    = tmpl.params.size() - std::size_t(has_pack);
            std::vector<std::optional<templates::Argument>> slots(fixed);
            std::map<std::string, std::size_t>              tparam_idx;
            for (std::size_t i = 0; i < fixed; ++i)
            {
                tparam_idx[tmpl.params[i].name] = i;
            }
            if (auto spec =
                    ttree.direct(tmpl.record_node, "member-specification"))
            {
                std::vector<TypeId> member_arg_types;
                for (auto entry :
                     ttree.collect(spec, "member-entry", opt_.max_region_nodes))
                {
                    auto member = ttree.direct(entry, "member-declaration");
                    if (!member)
                    {
                        continue;
                    }
                    if (auto msp = ttree.direct(member, "decl-specifier-seq"))
                    {
                        auto mlist =
                            ttree.direct(member, "member-declarator-list");
                        if (!mlist)
                        {
                            continue;
                        }
                        auto mtoks = ttree.tokens(msp, 16);
                        for (auto item : ttree.collect(
                                 mlist,
                                 "member-declarator",
                                 opt_.max_region_nodes
                             ))
                        {
                            if (member_arg_types.size() >= args.size())
                            {
                                break;
                            }
                            if (mtoks.size() == 1
                                && ttree.get(mtoks[0]).token
                                       == Token::Identifier)
                            {
                                if (auto it = tparam_idx.find(
                                        ttree.identifier(mtoks[0])
                                    );
                                    it != tparam_idx.end()
                                    && !slots[it->second])
                                {
                                    slots[it->second] =
                                        templates::Argument::type_arg(
                                            types_.unqualify(decay(
                                                types_,
                                                args[member_arg_types.size()]
                                                    .type
                                            ))
                                        );
                                }
                            }
                            member_arg_types.push_back(
                                args[member_arg_types.size()].type
                            );
                        }
                    }
                }
            }
            if (std::ranges::all_of(
                    slots,
                    [](auto& s)
                    {
                        return bool(s);
                    }
                ))
            {
                std::vector<templates::Argument> targs;
                for (auto& s : slots)
                {
                    targs.push_back(*s);
                }
                return instantiate_type_arguments(sym, std::move(targs));
            }
        }
        else if (record_templates_.contains(sym))
        {
            auto& rt = record_templates_.at(sym);
            if (args.size() <= rt.fields.size()
                && record_families_.at(sym).type_arity == 1 && args.size() >= 1)
            {
                return instantiate_type_arguments(
                    sym,
                    {templates::Argument::type_arg(
                        types_.unqualify(decay(types_, args[0].type))
                    )}
                );
            }
        }
        return std::nullopt;
    }

    std::pair<TypeId, Session::Init> Session::conversion_initializer(
        Tree&   tree,
        NodeId  n,
        ScopeId scope
    )
    {
        auto k = tree.kids(n);
        if (k.size() < 2)
        {
            fail(Error::Conflict, "type conversion shape");
        }
        Init init{};
        if (k.size() == 2 && tree.get(k[1]).symbol == "braced-init-list")
        {
            init = {k[1], true};
        }
        else if (
            (k.size() == 3 || k.size() == 4) && tree.spelling(k[1]) == "("
            && tree.spelling(k.back()) == ")"
        )
        {
            init = {
                k.size() == 4 ? tree.unwrap_optional(k[2]) : NodeId{},
                false,
                true
            };
        }
        else
        {
            fail(Error::Unsupported, "functional conversion form");
        }
        {
            auto ts    = tree.tokens(k.front(), opt_.max_region_nodes);
            auto cores = tree.collect(k.front(), "named-type-core", 4);
            if (!cores.empty())
            {
                NodeId core = cores.back();
                if (tree.direct(core, "simple-template-name"))
                {
                    try
                    {
                        auto sym = unique_syntax(tree, core, scope);
                        auto cid = canonical_type_template(sym);
                        if (record_templates_.contains(cid)
                            || ast_class_templates_.contains(cid))
                        {
                            if (auto deduced = deduce_class_template_type(
                                    tree,
                                    cid,
                                    scope,
                                    init
                                ))
                            {
                                publish_type(k.front(), *deduced);
                                return {*deduced, init};
                            }
                        }
                    }
                    catch (Failure const& e)
                    {
                        if (e.code() != Error::Type
                            && e.code() != Error::Missing
                            && e.code() != Error::Unsupported)
                        {
                            throw;
                        }
                    }
                }
            }
        }
        auto spec = specifiers(tree, k.front(), scope);
        if (spec.automatic || spec.constant || spec.immediate || spec.constinit_
            || spec.typedef_ || spec.external || spec.static_ || !spec.type)
        {
            fail(Error::Unsupported, "type conversion specifiers");
        }
        return {spec.type, init};
    }

    Session::EvalExpr Session::eval_type_conversion(
        Tree&    tree,
        TypeId   type,
        Init     init,
        ScopeId  scope,
        Builder& b
    )
    {
        init.expression = tree.unwrap_optional(init.expression);
        (void)ensure_complete_record(type);
        if (native_initializer_list_elems_.contains(types_.unqualify(type))
            && init.list)
        {
            auto id = temporary_object(b, type);
            auto elem_t =
                native_initializer_list_elems_.at(types_.unqualify(type));
            std::vector<std::uint64_t> vals;
            if (init.expression)
            {
                for (auto item : list_elements(tree, init.expression))
                {
                    auto ci = clause_init(tree, item);
                    if (!ci.expression)
                    {
                        fail(
                            Error::Unsupported,
                            "nested initializer_list element"
                        );
                    }
                    Builder pb           = b;
                    pb.immediate_context = true;
                    auto vx = expression(tree, ci.expression, scope, pb);
                    auto vr = converted(pb, vx, elem_t);
                    auto ev = evaluate(std::move(pb), vr);
                    if (ev.status != Status::Valid)
                    {
                        fail(ev.error, ev.message.c_str());
                    }
                    if (auto iv = std::get_if<Integer>(&ev.value))
                    {
                        vals.push_back(iv->bits);
                    }
                    else if (auto fv = std::get_if<Floating>(&ev.value))
                    {
                        vals.push_back(fv->bits);
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "non-scalar initializer_list element"
                        );
                    }
                }
            }
            init_list_literals_[id] = std::move(vals);
            b.temporaries.push_back(id);
            auto x           = object_expr(b, id, type, Category::PRValue);
            x.temporary_root = id;
            return x;
        }
        if (types_.is_void(type))
        {
            if (init.expression)
            {
                auto items = init.list ? list_elements(tree, init.expression)
                                       : tree.collect(
                                             init.expression,
                                             "initializer-clause",
                                             2
                                         );
                for (auto item : items)
                {
                    (void)expression(tree, item, scope, b);
                }
            }
            return {{types_.builtin(Builtin::Void)}, vm::invalid};
        }
        if (types_.record(type))
        {
            auto id = temporary_object(b, type);
            initialize_object(tree, id, init, scope, b);
            b.temporaries.push_back(id);
            auto x           = object_expr(b, id, type, Category::PRValue);
            x.temporary_root = id;
            return x;
        }
        if (!types_.arithmetic(type)
            && types_.get(type).kind != TypeKind::Pointer
            && types_.get(type).kind != TypeKind::Enum)
        {
            fail(
                Error::Unsupported,
                "functional conversion outside scalar/record subset"
            );
        }
        auto items =
            init.expression
                ? (init.list
                       ? list_elements(tree, init.expression)
                       : tree.collect(init.expression, "initializer-clause", 2))
                : std::vector<NodeId>{};
        if (items.empty())
        {
            return {{types_.unqualify(type)}, zero_value(b, type)};
        }
        if (items.size() != 1)
        {
            fail(Error::Unsupported, "scalar conversion arity");
        }
        auto value = expression(tree, items[0], scope, b);
        if (init.list)
        {
            check_narrowing(tree, items[0], scope, value.expr.type, type);
        }
        // A parenthesized functional conversion permits explicit
        // enum-to-integral and integral/enum-to-enum conversions. Do not turn
        // ordinary implicit conversions into a cast.
        if (!init.list && types_.get(value.expr.type).kind == TypeKind::Enum
            && types_.integral(type) && types_.representation(value.expr.type))
        {
            return {
                {types_.unqualify(type)},
                b.cast(value_reg(b, value), types_.integral(type)->format)
            };
        }
        if (!init.list && types_.get(type).kind == TypeKind::Enum
            && (types_.integral(value.expr.type)
                || types_.get(value.expr.type).kind == TypeKind::Enum)
            && types_.representation(type))
        {
            return {
                {types_.unqualify(type)},
                b.cast(value_reg(b, value), types_.representation(type)->format)
            };
        }
        return {{types_.unqualify(type)}, converted(b, value, type, true)};
    }

    Session::EvalExpr Session::type_conversion(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto [type, init] = conversion_initializer(tree, n, scope);
        return eval_type_conversion(tree, type, init, scope, b);
    }

    Session::EvalExpr Session::new_integral_expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto placement = tree.direct(n, "new-placement");
        auto id        = tree.direct(n, "new-type-id");
        if (!id)
        {
            fail(Error::Unsupported, "parenthesized new type-id not lowered");
        }
        auto sp = tree.direct(id, "type-specifier-seq");
        if (!sp)
        {
            fail(Error::Conflict, "new type specifier missing");
        }
        auto spec = specifiers(tree, sp, scope);
        auto t    = spec.type;
        if (spec.automatic || !t || contains(types_.get(t).cv, CV::Volatile))
        {
            fail(Error::Unsupported, "new requires concrete non-volatile type");
        }
        auto          nd    = tree.direct(id, "new-declarator");
        bool          array = bool(nd);
        std::uint32_t count;
        if (placement)
        {
            if (array)
            {
                fail(Error::Unsupported, "array placement new not lowered");
            }
            auto list = tree.direct(placement, "expression-list");
            auto args = list ? tree.collect(list, "initializer-clause", 2)
                             : std::vector<NodeId>{};
            if (args.size() != 1)
            {
                fail(
                    Error::Unsupported,
                    "placement new requires one pointer argument"
                );
            }
            auto argument = expression(tree, args.front(), scope, b);
            auto arg_pt   = decay(types_, argument.expr.type);
            if (types_.get(arg_pt).kind != TypeKind::Pointer)
            {
                fail(Error::Type, "placement new argument must be a pointer");
            }
            auto ut           = types_.unqualify(t);
            auto target_ptr_t = types_.pointer(ut);
            auto raw_ptr      = value_reg(b, argument);
            auto ptr          = (types_.unqualify(arg_pt) == target_ptr_t)
                                    ? raw_ptr
                                    : b.ptr_cast(raw_ptr, target_ptr_t, 0);
            auto initializer  = tree.direct(n, "new-initializer");
            if (types_.record(ut))
            {
                auto obj = project_object(b, ut, ptr);
                Init init{};
                if (initializer)
                {
                    if (auto braces =
                            tree.direct(initializer, "braced-init-list"))
                    {
                        init = {braces, true};
                    }
                    else if (
                        auto parens =
                            tree.direct(initializer, "expression-list")
                    )
                    {
                        init = {parens, false, true};
                    }
                    else
                    {
                        init.paren = true;
                    }
                }
                initialize_object_impl(
                    tree,
                    obj,
                    init,
                    scope,
                    b,
                    // A placement new without an initializer default-initializes
                    // the object. Only empty parentheses request zero initialization.
                    init.paren && !init.expression
                );
                publish_type(placement, target_ptr_t);
                return {{target_ptr_t}, ptr};
            }
            if (types_.integral(ut) && types_.get(ut).kind == TypeKind::Builtin
                && types_.unqualify(arg_pt) == target_ptr_t)
            {
                auto root = scope;
                while (scopes_.parent(root))
                {
                    root = scopes_.parent(root);
                }
                auto found = lookup(
                    root,
                    "@placement-new",
                    tree.get(n).span.range.begin
                );
                if (found.status == Status::Valid && found.symbols.size() == 1)
                {
                    auto format = types_.integral(ut)->format;
                    auto rptr   = b.reg();
                    b.emit(
                        {.op        = vm::Op::ReplaceIntegral,
                         .dst       = rptr,
                         .a         = raw_ptr,
                         .immediate = ut.slot,
                         .format    = format}
                    );
                    std::uint32_t reg = 0;
                    if (initializer)
                    {
                        auto braces =
                                 tree.direct(initializer, "braced-init-list"),
                             parens =
                                 tree.direct(initializer, "expression-list");
                        auto items =
                            braces ? list_elements(tree, braces)
                            : parens
                                ? tree.collect(parens, "initializer-clause", 2)
                                : std::vector<NodeId>{};
                        if (items.size() > 1)
                        {
                            fail(
                                Error::Type,
                                "scalar placement new has too many initializers"
                            );
                        }
                        if (items.empty())
                        {
                            reg = zero_value(b, ut);
                        }
                        else
                        {
                            auto init = clause_init(tree, items.front());
                            if (init.list || !init.expression)
                            {
                                fail(
                                    Error::Unsupported,
                                    "nested placement initializer"
                                );
                            }
                            auto x =
                                expression(tree, init.expression, scope, b);
                            if (braces)
                            {
                                check_narrowing(
                                    tree,
                                    init.expression,
                                    scope,
                                    x.expr.type,
                                    ut
                                );
                            }
                            reg = converted(b, x, ut);
                        }
                    }
                    b.emit(
                        {.op        = vm::Op::FinishReplaceIntegral,
                         .a         = rptr,
                         .b         = reg,
                         .aux       = initializer ? 1u : 0u,
                         .immediate = ut.slot,
                         .format    = format}
                    );
                    auto target = scopes_.get(found.symbols.front()).syntax;
                    publish(
                        placement,
                        PlacementAllocationTarget,
                        st::Value::node(target)
                    );
                    publish(
                        placement,
                        st::Field(st::Facet::Binding),
                        st::Value::node(target)
                    );
                    publish_type(placement, target_ptr_t);
                    return {{target_ptr_t}, rptr};
                }
            }
            if (initializer)
            {
                auto braces = tree.direct(initializer, "braced-init-list"),
                     parens = tree.direct(initializer, "expression-list");
                std::vector<EvalExpr> svals;
                if (braces)
                {
                    for (auto it_n : list_elements(tree, braces))
                    {
                        auto sub = clause_init(tree, it_n);
                        svals.push_back(
                            expression(tree, sub.expression, scope, b)
                        );
                    }
                }
                else if (parens)
                {
                    std::vector<std::pair<NodeId, bool>> sitems;
                    if (auto il = tree.direct(parens, "initializer-list"))
                    {
                        sitems = argument_items(
                            tree,
                            il,
                            "initializer-list",
                            "initializer-clause"
                        );
                    }
                    else
                    {
                        for (auto it_n :
                             tree.collect(parens, "initializer-clause", 2))
                        {
                            sitems.emplace_back(it_n, false);
                        }
                    }
                    for (auto [a, ex] : sitems)
                    {
                        if (ex)
                        {
                            for (auto& ev :
                                 expand_pack_argument(tree, a, scope, b))
                            {
                                svals.push_back(std::move(ev));
                            }
                        }
                        else
                        {
                            auto sub = clause_init(tree, a);
                            svals.push_back(
                                expression(tree, sub.expression, scope, b)
                            );
                        }
                    }
                }
                if (svals.size() > 1)
                {
                    fail(
                        Error::Type,
                        "scalar placement new has too many initializers"
                    );
                }
                std::uint32_t reg = vm::invalid;
                if (svals.empty())
                {
                    if (types_.get(ut).kind == TypeKind::Pointer)
                    {
                        reg = b.reg();
                        b.emit({.op = vm::Op::Null, .dst = reg});
                    }
                    else
                    {
                        reg = zero_value(b, ut);
                    }
                }
                else
                {
                    reg = converted(b, svals.front(), ut);
                }
                b.emit({.op = vm::Op::Store, .a = ptr, .b = reg});
            }
            publish_type(placement, target_ptr_t);
            return {{target_ptr_t}, ptr};
        }
        if (types_.record(t))
        {
            if (contains(types_.get(t).cv, CV::Volatile))
            {
                fail(
                    Error::Unsupported,
                    "non-placement new does not support volatile record"
                );
            }

            struct SuppressCleanupGuard
            {
                Builder& b;
                bool     old;

                ~SuppressCleanupGuard()
                {
                    b.suppress_cleanup = old;
                }
            } sc_guard{b, b.suppress_cleanup};

            b.suppress_cleanup = true;
            auto ut            = types_.unqualify(t);
            (void)ensure_complete_record(ut);
            if (abstract_record(ut))
            {
                fail(Error::Type, "cannot allocate abstract record");
            }
            if (array)
            {
                auto shape = tree.direct(nd, "noptr-new-declarator");
                if (!shape || tree.direct(shape, "noptr-new-declarator")
                    || tree.direct(shape, "attribute-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "only one-dimensional record new array"
                    );
                }
                auto size = tree.direct(shape, "expression");
                if (!size)
                {
                    fail(Error::Unsupported, "deduced new array bound");
                }
                auto x = expression(tree, size, scope, b);
                if (!types_.integral(decay(types_, x.expr.type)))
                {
                    fail(Error::Unsupported, "nonintegral new array count");
                }
                count = b.reg();
                b.move(count, value_reg(b, x));
            }
            auto initializer = tree.direct(n, "new-initializer");
            if (!array)
            {
                count    = b.integer(Integer::make({64, false, false}, 1));
                auto ptr = b.reg();
                b.emit(
                    {.op        = vm::Op::NewIntegral,
                     .dst       = ptr,
                     .a         = count,
                     .aux       = 1u,
                     .immediate = ut.slot,
                     .format    = {64, false, false}}
                );
                auto obj_id = project_object(b, ut, ptr);
                Init init;
                if (initializer)
                {
                    if (auto braces =
                            tree.direct(initializer, "braced-init-list"))
                    {
                        init = {braces, true};
                    }
                    else if (
                        auto exl = tree.direct(initializer, "expression-list")
                    )
                    {
                        init = {exl, false, true};
                    }
                    else
                    {
                        init.paren = true;
                    }
                }
                initialize_object(tree, obj_id, init, scope, b, init.paren);
                return {{types_.pointer(t)}, ptr};
            }
            auto          wide       = IntFormat{64, false, false};
            auto          alloc_cnt  = b.cast(count, wide);
            std::uint64_t extra      = 0;
            bool          has_cookie = record_needs_destructor(ut);
            if (has_cookie)
            {
                auto esz =
                    std::max<std::uint64_t>(1, object_layout(types_, ut).size);
                extra     = (8 + esz - 1) / esz;
                alloc_cnt = b.binary(
                    vm::Op::Add,
                    alloc_cnt,
                    b.integer(Integer::make(wide, extra))
                );
            }
            auto raw = b.reg();
            b.emit(
                {.op        = vm::Op::NewIntegral,
                 .dst       = raw,
                 .a         = alloc_cnt,
                 .aux       = 2u,
                 .immediate = ut.slot,
                 .format    = wide}
            );
            auto ptr = raw;
            if (has_cookie)
            {
                auto cookie_ptr = b.ptr_cast(
                    raw,
                    types_.pointer(types_.builtin(Builtin::ULongLong)),
                    0
                );
                b.emit(
                    {.op = vm::Op::Store,
                     .a  = cookie_ptr,
                     .b  = b.cast(count, wide)}
                );
                ptr = b.binary(
                    vm::Op::Offset,
                    raw,
                    b.integer(Integer::make(wide, extra)),
                    element_stride(ut)
                );
            }
            std::vector<NodeId> items;
            if (initializer)
            {
                auto braces = tree.direct(initializer, "braced-init-list"),
                     parens = tree.direct(initializer, "expression-list");
                if (braces)
                {
                    items = list_elements(tree, braces);
                }
                else if (parens)
                {
                    items = tree.collect(
                        parens,
                        "initializer-clause",
                        opt_.max_region_nodes
                    );
                }
            }
            std::uint64_t i         = 0;
            auto          ut_stride = element_stride(ut);
            for (auto item : items)
            {
                auto init = clause_init(tree, item);
                auto dst  = element_address(b, ptr, i++, ut_stride);
                initialize_object(
                    tree,
                    project_object(b, ut, dst),
                    init,
                    scope,
                    b
                );
            }
            auto index = b.reg(), bound = b.reg();
            b.move(index, b.integer(Integer::make(wide, i)));
            b.move(bound, b.cast(count, wide));
            auto one     = b.integer(Integer::make(wide, 1));
            auto start   = b.pc();
            auto test    = b.binary(vm::Op::Lt, index, bound);
            auto br      = b.emit({.op = vm::Op::Branch, .a = test});
            b.code[br].b = b.pc();
            auto addr    = b.binary(vm::Op::Offset, ptr, index, ut_stride);
            initialize_object(
                tree,
                project_object(b, ut, addr),
                {},
                scope,
                b,
                initializer != NodeId{}
            );
            b.move(index, b.binary(vm::Op::Add, index, one));
            b.emit({.op = vm::Op::Jump, .aux = start});
            b.code[br].aux = b.pc();
            return {{types_.pointer(t)}, ptr};
        }
        if (!types_.integral(t) || types_.get(t).kind == TypeKind::Enum)
        {
            fail(
                Error::Unsupported,
                "non-placement new supports nonvolatile integral objects only"
            );
        }
        auto format = types_.integral(t)->format;
        if (array)
        {
            auto shape = tree.direct(nd, "noptr-new-declarator");
            if (!shape || tree.direct(shape, "noptr-new-declarator")
                || tree.direct(shape, "attribute-specifier-seq"))
            {
                fail(
                    Error::Unsupported,
                    "only one-dimensional integral new array"
                );
            }
            auto size = tree.direct(shape, "expression");
            if (!size)
            {
                fail(Error::Unsupported, "deduced new array bound");
            }
            auto x = expression(tree, size, scope, b);
            if (!types_.integral(decay(types_, x.expr.type)))
            {
                fail(Error::Unsupported, "nonintegral new array count");
            }
            count = b.reg();
            b.move(count, value_reg(b, x));
        }
        else
        {
            count = b.integer(Integer::make({64, false, false}, 1));
        }
        auto initializer = tree.direct(n, "new-initializer");
        if (!initializer && contains(types_.get(t).cv, CV::Const))
        {
            fail(Error::Type, "const new requires initialization");
        }
        auto ptr = b.reg();
        b.emit(
            {.op        = vm::Op::NewIntegral,
             .dst       = ptr,
             .a         = count,
             .aux       = array ? 2u : 1u,
             .immediate = types_.unqualify(t).slot,
             .format    = format}
        );
        if (initializer)
        {
            auto braces = tree.direct(initializer, "braced-init-list"),
                 parens = tree.direct(initializer, "expression-list");
            std::vector<NodeId> items;
            if (braces)
            {
                items = list_elements(tree, braces);
            }
            else if (parens)
            {
                items = tree.collect(
                    parens,
                    "initializer-clause",
                    opt_.max_region_nodes
                );
            }
            if (!array && items.size() > 1)
            {
                fail(Error::Type, "scalar new has too many initializers");
            }
            auto          t_stride = element_stride(t);
            std::uint64_t i        = 0;
            for (auto item : items)
            {
                auto init = clause_init(tree, item);
                if (init.list || !init.expression)
                {
                    fail(Error::Unsupported, "nested new initializer");
                }
                auto x = expression(tree, init.expression, scope, b);
                if (braces)
                {
                    check_narrowing(
                        tree,
                        init.expression,
                        scope,
                        x.expr.type,
                        t
                    );
                }
                auto reg = converted(b, x, t);
                auto dst = element_address(b, ptr, i++, t_stride);
                b.emit({.op = vm::Op::Store, .a = dst, .b = reg});
            }
            if (!array)
            {
                if (items.empty())
                {
                    b.emit(
                        {.op = vm::Op::Store, .a = ptr, .b = zero_value(b, t)}
                    );
                }
            }
            else
            {
                auto index = b.reg();
                auto bound = b.reg();
                auto wide  = IntFormat{64, false, false};
                b.move(index, b.integer(Integer::make(wide, i)));
                b.move(bound, b.cast(count, wide));
                auto one     = b.integer(Integer::make(wide, 1)),
                     zero    = zero_value(b, t);
                auto start   = b.pc();
                auto test    = b.binary(vm::Op::Lt, index, bound);
                auto br      = b.emit({.op = vm::Op::Branch, .a = test});
                b.code[br].b = b.pc();
                auto addr    = b.binary(vm::Op::Offset, ptr, index, t_stride);
                b.emit({.op = vm::Op::Store, .a = addr, .b = zero});
                b.move(index, b.binary(vm::Op::Add, index, one));
                b.emit({.op = vm::Op::Jump, .aux = start});
                b.code[br].aux = b.pc();
            }
        }
        return {{types_.pointer(t)}, ptr};
    }

    Session::EvalExpr Session::make_info_span_expr(
        Builder&                b,
        std::vector<Reflection> seq
    )
    {
        auto seq_id = std::uint32_t(meta_sequences_.size());
        auto count  = seq.size();
        meta_sequences_.push_back(std::move(seq));
        auto  obj    = temporary_object(b, native_info_span_type_);
        auto& o      = b.objects.at(obj);
        auto  sz_fmt = types_.integral(size_type())->format;
        if (o.children.size() >= 2)
        {
            auto fp1 = b.reg();
            b.emit(
                {.op = vm::Op::Project, .dst = fp1, .a = o.address, .aux = 1}
            );
            b.emit(
                {.op = vm::Op::Store,
                 .a  = fp1,
                 .b  = b.integer(Integer::make(sz_fmt, count))}
            );
        }
        if (o.children.size() >= 3)
        {
            auto fp2 = b.reg();
            b.emit(
                {.op = vm::Op::Project, .dst = fp2, .a = o.address, .aux = 2}
            );
            b.emit(
                {.op = vm::Op::Store,
                 .a  = fp2,
                 .b  = b.integer(Integer::make(sz_fmt, seq_id))}
            );
        }
        b.meta_seq_objects.emplace(obj, seq_id);
        b.temporaries.push_back(obj);
        auto x = object_expr(b, obj, native_info_span_type_, Category::PRValue);
        x.temporary_root = obj;
        return x;
    }

    AccessContext Session::eval_access_context_expr(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        AccessContext ctx{};
        ctx.mode          = AccessMode::Current;
        ctx.current_scope = scope;
        auto ev           = expression(tree, n, scope, b);
        if (ev.object != vm::invalid)
        {
            if (auto mit = b.meta_seq_objects.find(ev.object);
                mit != b.meta_seq_objects.end())
            {
                if (mit->second == 2)
                {
                    ctx.mode = AccessMode::Unchecked;
                }
                else if (mit->second == 1)
                {
                    ctx.mode = AccessMode::Current;
                }
                else if (mit->second == 3)
                {
                    ctx.mode = AccessMode::Via;
                    if (ev.reflection
                        && ev.reflection->kind == ReflectKind::Type)
                    {
                        ctx.via_class = ev.reflection->type;
                    }
                }
                else
                {
                    ctx.mode = AccessMode::Unprivileged;
                }
                return ctx;
            }
        }
        auto ctx_text = tree.text(n);
        if (ctx_text.find("unchecked") != std::string::npos)
        {
            ctx.mode = AccessMode::Unchecked;
        }
        else if (ctx_text.find("unprivileged") != std::string::npos)
        {
            ctx.mode = AccessMode::Unprivileged;
        }
        return ctx;
    }

    std::vector<Session::Reflection> Session::evaluate_meta_sequence(
        Tree&    tree,
        NodeId   expr_node,
        ScopeId  scope,
        Builder* b
    )
    {
        auto calls = tree.collect(
            expr_node,
            "function-call-expression",
            opt_.max_region_nodes
        );
        if (calls.empty())
        {
            fail(
                Error::Unsupported,
                "range expansion requires a std.meta sequence query"
            );
        }
        NodeId call_node = calls.front();
        for (auto c : calls)
        {
            if (tree.get(c).span.range.length
                > tree.get(call_node).span.range.length)
            {
                call_node = c;
            }
        }
        auto ck = tree.kids(call_node);
        if (ck.size() < 3)
        {
            fail(Error::Conflict, "meta sequence call shape");
        }
        auto found = lookup_syntax(tree, ck.front(), scope);
        if (found.status != Status::Valid || found.symbols.size() != 1)
        {
            fail(
                Error::Unsupported,
                "range expansion requires a std.meta sequence query"
            );
        }
        auto sym   = found.symbols.front();
        auto elist = tree.direct(call_node, "expression-list");
        auto ilist = elist ? tree.direct(elist, "initializer-list") : NodeId{};
        auto cargs = ilist ? argument_items(
                                 tree,
                                 ilist,
                                 "initializer-list",
                                 "initializer-clause"
                             )
                           : std::vector<std::pair<NodeId, bool>>{};
        if (native_meta_template_specials_.contains(sym)
            && native_meta_template_specials_.at(sym)
                   == NativeMetaSpecial::DefineStaticArray)
        {
            if (cargs.size() != 1)
            {
                fail(Error::Type, "define_static_array arity");
            }
            return evaluate_meta_sequence(tree, cargs[0].first, scope, b);
        }
        if (!native_meta_specials_.contains(sym))
        {
            fail(
                Error::Unsupported,
                "range expansion requires a std.meta sequence query"
            );
        }
        auto kind = native_meta_specials_.at(sym);
        if (kind == NativeMetaSpecial::DefineStaticArray)
        {
            if (cargs.size() != 1)
            {
                fail(Error::Type, "define_static_array arity");
            }
            return evaluate_meta_sequence(tree, cargs[0].first, scope, b);
        }
        if (cargs.empty() || cargs.size() > 2 || cargs[0].second)
        {
            fail(Error::Type, "std.meta sequence query arity");
        }
        auto target_r = evaluate_reflection(tree, cargs[0].first, scope);
        AccessContext ctx{};
        ctx.mode          = AccessMode::Current;
        ctx.current_scope = scope;
        if (cargs.size() == 2)
        {
            if (b)
            {
                ctx = eval_access_context_expr(tree, cargs[1].first, scope, *b);
            }
            else
            {
                Builder tb(opt_.lowering);
                ctx = eval_access_context_expr(tree, cargs[1].first, scope, tb);
            }
        }
        return collect_meta_sequence_internal(target_r, kind, ctx);
    }

    Session::EvalExpr Session::eval_native_meta_method(
        Builder&                  b,
        EvalExpr const&           receiver,
        NativeMetaSpecial         kind,
        std::span<EvalExpr const> values
    )
    {
        if (kind == NativeMetaSpecial::AccessContextVia)
        {
            if (values.size() != 1)
            {
                fail(Error::Type, "access_context::via arity");
            }
            Reflection via_r{};
            if (values[0].reflection)
            {
                via_r = *values[0].reflection;
            }
            else if (values[0].reg != vm::invalid)
            {
                Builder mb = b;
                via_r =
                    resolve_reflection(evaluate(std::move(mb), values[0].reg));
            }
            else
            {
                fail(Error::Type, "via requires reflection argument");
            }
            auto  obj = temporary_object(b, native_access_context_type_);
            auto& ao  = b.objects.at(obj);
            for (std::size_t ci = 0; ci < ao.children.size(); ++ci)
            {
                auto cid = ao.children[ci];
                if (types_.get(b.objects.at(cid).type).kind
                    == TypeKind::MetaInfo)
                {
                    if (ci == 1)
                    {
                        EvalExpr ve{{types_.meta_info()}};
                        ve.reflection = via_r;
                        initialize_leaf(b, cid, ve);
                    }
                    else
                    {
                        initialize_leaf(
                            b,
                            cid,
                            {{types_.meta_info()},
                             zero_value(b, types_.meta_info())}
                        );
                    }
                }
            }
            b.meta_seq_objects.emplace(obj, 3u);
            b.temporaries.push_back(obj);
            auto x = object_expr(
                b,
                obj,
                native_access_context_type_,
                Category::PRValue
            );
            x.temporary_root = obj;
            x.reflection     = via_r;
            return x;
        }
        std::uint32_t seq_id = vm::invalid;
        if (receiver.object != vm::invalid
            && b.meta_seq_objects.contains(receiver.object))
        {
            seq_id = b.meta_seq_objects.at(receiver.object);
        }
        else if (
            receiver.symbol && constexpr_info_spans_.contains(receiver.symbol)
        )
        {
            seq_id = constexpr_info_spans_.at(receiver.symbol);
        }
        else if (
            receiver.object != vm::invalid
            && b.objects.at(receiver.object).children.size() >= 3
        )
        {
            auto& o   = b.objects.at(receiver.object);
            auto  fp2 = b.reg();
            b.emit(
                {.op = vm::Op::Project, .dst = fp2, .a = o.address, .aux = 2}
            );
            auto lv = b.reg();
            b.emit({.op = vm::Op::Load, .dst = lv, .a = fp2});
            Builder mb = b;
            auto    ev = evaluate(std::move(mb), lv);
            if (ev.status == Status::Valid)
            {
                if (auto iv = std::get_if<Integer>(&ev.value))
                {
                    seq_id = std::uint32_t(iv->bits);
                }
            }
        }
        if (seq_id >= meta_sequences_.size())
        {
            fail(
                Error::Type,
                "info_span value lacks compile-time meta sequence"
            );
        }
        auto& seq = meta_sequences_[seq_id];
        if (kind == NativeMetaSpecial::MetaSeqSize)
        {
            return {
                {size_type()},
                b.integer(
                    Integer::make(
                        types_.integral(size_type())->format,
                        seq.size()
                    )
                )
            };
        }
        if (kind == NativeMetaSpecial::MetaSeqAt)
        {
            if (values.size() != 1)
            {
                fail(Error::Type, "info_span::operator[] arity");
            }
            Builder mb = b;
            auto    ev = evaluate(std::move(mb), value_reg(mb, values[0]));
            if (ev.status != Status::Valid)
            {
                fail(ev.error, ev.message.c_str());
            }
            auto iv = std::get_if<Integer>(&ev.value);
            if (!iv || iv->negative() || iv->bits >= seq.size())
            {
                fail(Error::Bounds, "info_span index out of bounds");
            }
            EvalExpr out{{types_.meta_info()}};
            out.reflection = seq[std::size_t(iv->bits)];
            return out;
        }
        fail(Error::Unsupported, "unsupported native meta method");
    }

    std::uint32_t Session::emit_backend_intrinsic_call(
        Builder&                       b,
        std::string_view               fn_name,
        TypeId                         ret,
        std::span<TypeId const>        ptypes,
        std::span<std::uint32_t const> args,
        FileId                         file,
        NodeId                         syn
    )
    {
        auto          it  = synthetic_intrinsics_.find(fn_name);
        std::uint32_t fid = vm::invalid;
        if (it != synthetic_intrinsics_.end())
        {
            fid = it->second.second;
        }
        else
        {
            auto                sc = scopes_.create(file);
            std::vector<TypeId> pv(ptypes.begin(), ptypes.end());
            auto                sig = types_.function(ret, std::move(pv));
            auto                sym = scopes_.declare(
                sc,
                {std::string(fn_name), NameKind::Function, sig, syn, file, 0}
            );
            scopes_.close(sc);
            if (functions_.size() >= opt_.max_functions)
            {
                fail(Error::Budget, "intrinsic function budget");
            }
            fid        = std::uint32_t(functions_.size());
            auto arity = std::uint32_t(ptypes.size());
            functions_.push_back(
                {std::max<std::uint32_t>(1, arity),
                 arity,
                 false,
                 {{.op = vm::Op::NonConstant}}}
            );
            function_ids_.emplace(sym, fid);
            function_params_[fid]  = {ptypes.begin(), ptypes.end()};
            function_returns_[fid] = ret;
            synthetic_intrinsics_.emplace(
                std::string(fn_name),
                std::pair{sym, fid}
            );
        }
        std::uint32_t first = 0;
        if (!args.empty())
        {
            first = b.reg();
            for (std::size_t i = 1; i < args.size(); ++i)
            {
                (void)b.reg();
            }
            for (std::size_t i = 0; i < args.size(); ++i)
            {
                b.move(first + std::uint32_t(i), args[i]);
            }
        }
        auto dst = b.reg();
        b.emit({.op = vm::Op::Call, .dst = dst, .a = first, .aux = fid});
        b.calls = true;
        return dst;
    }
}  // namespace light::sema
