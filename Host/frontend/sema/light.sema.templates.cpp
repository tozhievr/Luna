// light::sema::Session - template publication, lookup, record specialisation,
// packs. Member definitions moved verbatim out of light.sema.cppm by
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

    SymbolId Session::unary_variable_template_argument(templates::Argument a)
    {
        if (a.kind != templates::ArgKind::Template)
        {
            fail(Error::Type, "variable template argument required");
        }
        auto it = variable_template_entities_.find(a.entity);
        if (it == variable_template_entities_.end())
        {
            fail(Error::Type, "template argument is not a variable template");
        }
        auto& ps = variable_templates_.at(it->second).parameters;
        if (ps.size() != 1
            || ps.front().parameter.kind != templates::ArgKind::Type
            || ps.front().parameter.pack)
        {
            fail(
                Error::Type,
                "variable template argument requires unary type signature"
            );
        }
        return it->second;
    }

    SymbolId Session::unary_concept_argument(templates::Argument a)
    {
        if (a.kind != templates::ArgKind::Template)
        {
            fail(Error::Type, "concept template argument required");
        }
        auto it = concept_entities_.find(a.entity);
        if (it == concept_entities_.end())
        {
            fail(Error::Type, "template argument is not a concept");
        }
        auto& ps = concepts_.at(it->second).parameters;
        if (ps.size() != 1 || ps[0].parameter.kind != templates::ArgKind::Type
            || ps[0].parameter.pack)
        {
            fail(
                Error::Unsupported,
                "concept template argument requires unary type signature"
            );
        }
        return it->second;
    }

    NodeId Session::type_node(TypeId id)
    {
        if (auto it = type_nodes_.find(id); it != type_nodes_.end())
        {
            return it->second;
        }
        // Canonical structural types only refer to earlier type IDs. Publish
        // children first, iteratively, independent of source AST depth.
        std::vector<TypeId> todo{id};
        std::size_t         steps = 0;
        while (!todo.empty())
        {
            if (++steps > opt_.max_types)
            {
                fail(Error::Budget, "type materialization budget");
            }
            auto current = todo.back();
            if (type_nodes_.contains(current))
            {
                todo.pop_back();
                continue;
            }
            auto& t    = types_.get(current);
            bool  wait = false;
            if (t.element && !type_nodes_.contains(t.element))
            {
                todo.push_back(t.element);
                wait = true;
            }
            for (auto p : t.parameters)
            {
                if (!type_nodes_.contains(p))
                {
                    todo.push_back(p);
                    wait = true;
                }
            }
            if (wait)
            {
                continue;
            }
            if (t.parameters.size() > 65'536)
            {
                fail(Error::Budget, "semantic type parameter budget");
            }
            std::vector<std::pair<st::FieldKey, st::Value>> values = {
                {st::Field(st::Facet::SyntaxClosed), st::Value::boolean(true)},
                {TypeOwner, st::Value::u64(current.owner)},
                {TypeSlot, st::Value::u64(current.slot)},
                {TypeForm, st::Value::u64(unsigned(t.kind))},
                {TypeQualifiers, st::Value::u64(unsigned(t.cv))},
                {TypeBuiltin, st::Value::u64(unsigned(t.builtin))},
                {TypeExtent, st::Value::u64(t.extent)},
                {TypeFlags,
                 st::Value::u64(
                     (t.variadic ? 1u : 0u) | (t.noexcept_ ? 2u : 0u)
                     | (t.scoped_enum ? 4u : 0u)
                 )},
                {TypeParamCount, st::Value::u64(t.parameters.size())}
            };
            if (t.element)
            {
                values.push_back(
                    {TypeElement, st::Value::node(type_nodes_.at(t.element))}
                );
            }
            if (t.entity)
            {
                values.push_back({TypeEntity, st::Value::node(t.entity)});
            }
            for (std::uint32_t i = 0; i < t.parameters.size(); ++i)
            {
                values.push_back(
                    {TypeParameter(i),
                     st::Value::node(type_nodes_.at(t.parameters[i]))}
                );
            }
            std::vector<st::FieldKey> keys;
            keys.reserve(values.size());
            for (auto& v : values)
            {
                keys.push_back(v.first);
            }
            auto            n = graph_->create(ast::NodeKind::TypeId, {}, keys);
            st::PartialNode patch;
            for (auto& [k, v] : values)
            {
                patch.set({n, k}, std::move(v), 0, true);
            }
            graph_->apply(std::move(patch));
            type_nodes_.emplace(current, n);
            todo.pop_back();
        }
        return type_nodes_.at(id);
    }

    bool Session::raw_publish(NodeId n, st::FieldKey key, st::Value value)
    {
        if (graph_->try_publish_fact(n, key, value)) return true;
        auto a = graph_->declare(n, key);
        auto r = graph_->read(a);
        if (r.final())
        {
            bool equal = false;
            if (auto x = value.get<NodeId>())
            {
                auto y = r.value.get<NodeId>();
                equal  = y && *x == *y;
            }
            else if (auto x = value.get<std::uint64_t>())
            {
                auto y = r.value.get<std::uint64_t>();
                equal  = y && *x == *y;
            }
            else if (auto x = value.get<bool>())
            {
                auto y = r.value.get<bool>();
                equal  = y && *x == *y;
            }
            else
            {
                equal = value.absent() && r.value.absent();
            }
            if (!equal)
            {
                NodeId span_node = n;
                if (auto orig = graph_->try_read({n, InstanceOrigin}))
                {
                    if (auto* on = orig->value.get<NodeId>())
                    {
                        span_node = *on;
                    }
                }
                DiagSpan dsp{};
                if (auto sr = graph_->try_read(
                        {span_node, st::Field(st::Facet::Range)}
                    ))
                {
                    if (auto* sp = sr->value.get<st::SourceSpan>())
                    {
                        dsp = to_diag_span(*sp);
                    }
                }
                fail_diag(
                    Error::Conflict,
                    static_cast<std::uint32_t>(
                        diagnostics::ErrorCode::
                            DeclarationConflictingDeclaration
                    ),
                    "conflicting semantic field publication (node="
                        + std::to_string(n.slot)
                        + ", facet=" + std::to_string(unsigned(key.facet))
                        + ", ordinal=" + std::to_string(key.ordinal) + ")",
                    dsp
                );
            }
            return false;
        }
        st::PartialNode patch;
        patch.set(a, std::move(value), r.version, true);
        graph_->apply(std::move(patch));
        return true;
    }

    NodeId Session::annotation_node(NodeId n)
    {
        if (!annotation_ || !n)
        {
            return n;
        }
        auto& ctx = *annotation_;
        if (auto it = ctx.nodes.find(n); it != ctx.nodes.end())
        {
            return it->second;
        }
        auto info = graph_->info(n);
        if (info.file != ctx.span.file)
        {
            return n;
        }
        auto r    = graph_->try_read({n, st::Field(st::Facet::Range)});
        auto span = r ? r->value.get<st::SourceSpan>() : nullptr;
        if (!span || span->range.begin < ctx.span.range.begin
            || span->range.end() > ctx.span.range.end())
        {
            return n;
        }
        if (ctx.nodes.size() >= opt_.max_region_nodes
            || ctx.nodes.size() >= 0x100000u)
        {
            fail(Error::Budget, "specialization annotation budget");
        }
        auto instance = graph_->create_annotation();
        raw_publish(
            instance,
            InstanceSyntaxKind,
            st::Value::u64(unsigned(info.kind))
        );
        raw_publish(instance, InstanceOrigin, st::Value::node(n));
        raw_publish(
            ctx.root,
            InstanceAnnotation(std::uint32_t(ctx.nodes.size())),
            st::Value::node(instance)
        );
        ctx.nodes.emplace(n, instance);
        return instance;
    }

    Lookup Session::qualified_lookup(
        ScopeId                      scope,
        std::span<std::string const> names,
        ByteOffset                   point,
        bool                         absolute
    )
    {
        if (lookup_point_override_)
        {
            point = *lookup_point_override_;
        }
        if (names.empty())
        {
            return {Status::Invalid};
        }
        auto origin_file = scopes_.file_of(scope);
        if (absolute)
        {
            while (scopes_.parent(scope))
            {
                scope = scopes_.parent(scope);
            }
        }
        auto qpoint = [&](ScopeId s)
        {
            return scopes_.file_of(s) == origin_file ? point
                                                     : scopes_.watermark_of(s);
        };
        auto r = absolute
                     ? (
                           [&]
                           {
                               auto qp = qpoint(scope);
                               if (scopes_.file_of(scope) == origin_file)
                               {
                                   scopes_.advance_chain(scope, qp);
                               }
                               return scopes_.lookup(scope, names[0], qp, true);
                           }()
                       )
                     : lookup(scope, names[0], point);
        for (std::size_t i = 1; i < names.size(); ++i)
        {
            if (r.status != Status::Valid)
            {
                return r;
            }
            if (r.symbols.size() != 1)
            {
                return {Status::Unsupported};
            }
            auto& d = scopes_.get(r.symbols[0]);
            if (d.kind != NameKind::Namespace && d.kind != NameKind::Type)
            {
                return {Status::Invalid};
            }
            ScopeId ms = d.member_scope;
            if (!ms && d.kind == NameKind::Type && d.type)
            {
                auto ut = types_.unqualify(d.type);
                (void)ensure_complete_record(ut);
                if (auto nit = nominal_scopes_.find(types_.get(ut).entity);
                    nit != nominal_scopes_.end())
                {
                    ms = nit->second;
                }
            }
            if (!ms)
            {
                return {Status::Invalid};
            }
            scope = ms;
            if (d.kind == NameKind::Type)
            {
                auto lookup_in_type_scope = [&](ScopeId ts_id) -> Lookup
                {
                    if (scopes_.is_closed(ts_id))
                    {
                        return scopes_.lookup(
                            ts_id,
                            names[i],
                            std::numeric_limits<ast::ByteOffset>::max(),
                            true
                        );
                    }
                    auto ex = scopes_.existing(ts_id, names[i]);
                    return ex.empty() ? Lookup{Status::Invalid}
                                      : Lookup{Status::Valid, std::move(ex)};
                };
                r = lookup_in_type_scope(scope);
                if (r.status == Status::Invalid
                    && (types_.record(d.type)
                        || record_scope_bases_.contains(scope)))
                {
                    auto find_in_bases = [&](auto&&  self,
                                             TypeId  rec_ty,
                                             ScopeId rec_sc) -> Lookup
                    {
                        auto try_base_type = [&](TypeId raw_bt) -> Lookup
                        {
                            auto bt = types_.unqualify(raw_bt);
                            (void)ensure_complete_record(bt);
                            ScopeId bsc{};
                            if (auto nit =
                                    nominal_scopes_.find(types_.get(bt).entity);
                                nit != nominal_scopes_.end())
                            {
                                bsc     = nit->second;
                                auto br = lookup_in_type_scope(bsc);
                                if (br.status == Status::Valid)
                                {
                                    return br;
                                }
                            }
                            return self(self, bt, bsc);
                        };
                        if (auto* rec = types_.record(rec_ty))
                        {
                            for (auto& bs : rec->bases)
                            {
                                auto br = try_base_type(bs.type);
                                if (br.status == Status::Valid)
                                {
                                    return br;
                                }
                            }
                        }
                        else if (rec_sc)
                        {
                            if (auto bit = record_scope_bases_.find(rec_sc);
                                bit != record_scope_bases_.end())
                            {
                                for (auto bt : bit->second)
                                {
                                    auto br = try_base_type(bt);
                                    if (br.status == Status::Valid)
                                    {
                                        return br;
                                    }
                                }
                            }
                        }
                        return {Status::Invalid};
                    };
                    r = find_in_bases(
                        find_in_bases,
                        types_.unqualify(d.type),
                        scope
                    );
                }
            }
            else
            {
                auto qp = qpoint(scope);
                if (scopes_.file_of(scope) == origin_file)
                {
                    scopes_.advance_if_open(scope, qp);
                }
                r = scopes_.lookup(scope, names[i], qp, true);
            }
        }
        return r;
    }

    Lookup Session::lookup_syntax(Tree& tree, NodeId n, ScopeId scope)
    {
        auto splices =
            tree.collect(n, "splice-scope-specifier", opt_.max_region_nodes);
        if (!splices.empty())
        {
            if (splices.size() != 1)
            {
                fail(Error::Unsupported, "multiple scope splices");
            }
            auto                part  = splices.front();
            auto                range = tree.get(part).span.range;
            auto                ts    = tree.tokens(n, 256);
            std::vector<NodeId> suffix;
            for (auto t : ts)
            {
                auto tr = tree.get(t).span.range;
                if (tr.end() <= range.begin)
                {
                    if (tree.get(t).token != Token::KwTypename)
                    {
                        fail(Error::Unsupported, "nonleading scope splice");
                    }
                }
                else if (tr.begin >= range.end())
                {
                    suffix.push_back(t);
                }
            }
            if (suffix.size() < 2 || suffix.size() % 2)
            {
                fail(Error::Unsupported, "scope splice suffix shape");
            }
            auto   owner = splice_scope(tree, part, scope);
            Lookup found;
            for (std::size_t i = 0; i < suffix.size(); i += 2)
            {
                if (tree.get(suffix[i]).token != Token::ScopeResolution
                    || tree.get(suffix[i + 1]).token != Token::Identifier)
                {
                    fail(
                        Error::Unsupported,
                        "scope splice suffix must be ordinary qualified names"
                    );
                }
                auto point = tree.get(suffix[i + 1]).span.range.begin;
                scopes_.advance_chain(owner, point);
                found = scopes_.lookup(
                    owner,
                    tree.identifier(suffix[i + 1]),
                    point,
                    true
                );
                if (i + 2 < suffix.size())
                {
                    if (found.status != Status::Valid)
                    {
                        return found;
                    }
                    if (found.symbols.size() != 1)
                    {
                        return {Status::Unsupported};
                    }
                    auto& d = scopes_.get(found.symbols.front());
                    if (d.kind != NameKind::Namespace || !d.member_scope)
                    {
                        return {Status::Unsupported};
                    }
                    owner = d.member_scope;
                }
            }
            return found;
        }
        auto ts = tree.tokens(n, 256);
        if (!ts.empty() && tree.get(ts.front()).token == Token::KwTypename)
        {
            if (tree.get(n).symbol != "typename-specifier")
            {
                fail(Error::Unsupported, "typename outside a type specifier");
            }
            ts.erase(ts.begin());
        }
        if (ts.empty())
        {
            fail(Error::Type, "empty qualified name");
        }
        // Handle qualified names with template-id in qualifier, e.g.
        // `is_same<int, int>::value` or `ns::Foo<T>::member`!
        if (auto sids =
                tree.collect(n, "simple-template-id", opt_.max_region_nodes);
            !sids.empty())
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
            auto sid_begin = tree.get(outer_sid).span.range.begin;
            auto sid_end   = tree.get(outer_sid).span.range.end();
            std::vector<std::string> tail_names;
            for (auto tk : ts)
            {
                if (tree.get(tk).span.range.begin < sid_end)
                {
                    continue;
                }
                if (tree.get(tk).token == Token::Identifier)
                {
                    tail_names.push_back(tree.identifier(tk));
                }
            }
            if (!tail_names.empty())
            {
                std::vector<std::string> pre_names;
                bool                     pre_abs = false;
                for (auto tk : ts)
                {
                    if (tree.get(tk).span.range.begin >= sid_begin)
                    {
                        break;
                    }
                    if (tree.get(tk).token == Token::ScopeResolution
                        && pre_names.empty())
                    {
                        pre_abs = true;
                    }
                    else if (tree.get(tk).token == Token::Identifier)
                    {
                        pre_names.push_back(tree.identifier(tk));
                    }
                }
                SymbolId tsym{};
                if (!pre_names.empty())
                {
                    auto tname_node = tree.direct(outer_sid, "template-name");
                    auto ttok = tname_node ? tree.simple_identifier(tname_node)
                                           : NodeId{};
                    pre_names.push_back(tree.identifier(ttok));
                    auto fq = qualified_lookup(
                        scope,
                        pre_names,
                        tree.get(ttok).span.range.begin,
                        pre_abs
                    );
                    if (fq.status != Status::Valid || fq.symbols.size() != 1)
                    {
                        return {Status::Invalid};
                    }
                    tsym = fq.symbols.front();
                }
                TypeId cur_ty = types_.unqualify(
                    instantiate_type(tree, outer_sid, scope, NodeId{}, tsym)
                );
                Lookup found{Status::Invalid};
                for (std::size_t ti = 0; ti < tail_names.size(); ++ti)
                {
                    auto& tv = types_.get(cur_ty);
                    if (tv.kind != TypeKind::Record
                        && tv.kind != TypeKind::Enum)
                    {
                        return {Status::Invalid};
                    }
                    auto find_in_record = [&](auto&& self,
                                              TypeId rec_ty) -> Lookup
                    {
                        (void)ensure_complete_record(rec_ty);
                        auto ms_it =
                            nominal_scopes_.find(types_.get(rec_ty).entity);
                        if (ms_it != nominal_scopes_.end())
                        {
                            auto r=scopes_.is_closed(ms_it->second)
                                    ?scopes_.lookup(ms_it->second,tail_names[ti],std::numeric_limits<ast::ByteOffset>::max(),true)
                                    :([&]()->Lookup{auto ex=scopes_.existing(ms_it->second,tail_names[ti]);return ex.empty()?Lookup{Status::Invalid}:Lookup{Status::Valid,std::move(ex)};})();
                            if (r.status == Status::Valid)
                            {
                                return r;
                            }
                        }
                        if (auto* rec = types_.record(rec_ty))
                        {
                            for (auto& b : rec->bases)
                            {
                                auto r = self(self, types_.unqualify(b.type));
                                if (r.status == Status::Valid)
                                {
                                    return r;
                                }
                            }
                        }
                        return {Status::Invalid};
                    };
                    found = find_in_record(find_in_record, cur_ty);
                    if (found.status != Status::Valid)
                    {
                        return found;
                    }
                    if (ti + 1 < tail_names.size())
                    {
                        if (found.symbols.size() != 1)
                        {
                            return {Status::Unsupported};
                        }
                        auto& md = scopes_.get(found.symbols.front());
                        if (md.kind != NameKind::Type)
                        {
                            return {Status::Invalid};
                        }
                        cur_ty = types_.unqualify(md.type);
                    }
                }
                return found;
            }
            if (!std::ranges::any_of(
                    ts,
                    [&](auto tk)
                    {
                        return tree.get(tk).span.range.begin >= sid_end
                               && (tree.get(tk).token == Token::ScopeResolution
                                   || tree.get(tk).token == Token::Identifier);
                    }
                ))
            {
                std::vector<std::string> pre_names;
                bool                     pre_abs = false;
                for (auto tk : ts)
                {
                    if (tree.get(tk).span.range.begin >= sid_begin)
                    {
                        break;
                    }
                    if (tree.get(tk).token == Token::ScopeResolution
                        && pre_names.empty())
                    {
                        pre_abs = true;
                    }
                    else if (tree.get(tk).token == Token::Identifier)
                    {
                        pre_names.push_back(tree.identifier(tk));
                    }
                }
                auto tname_node = tree.direct(outer_sid, "template-name");
                auto ttok =
                    tname_node ? tree.simple_identifier(tname_node) : NodeId{};
                if (ttok)
                {
                    if (pre_names.empty() && !pre_abs)
                    {
                        return lookup(
                            scope,
                            tree.identifier(ttok),
                            tree.get(ttok).span.range.begin
                        );
                    }
                    pre_names.push_back(tree.identifier(ttok));
                    return qualified_lookup(
                        scope,
                        pre_names,
                        tree.get(ttok).span.range.begin,
                        pre_abs
                    );
                }
            }
        }
        if (auto op_ids = tree.collect(n, "operator-function-id", 4);
            !op_ids.empty())
        {
            NodeId op_id    = op_ids.front();
            auto   op_range = tree.get(op_id).span.range;
            if (op_range.end() == tree.get(n).span.range.end())
            {
                auto ots = tree.tokens(op_id, 8);
                if (ots.size() >= 2
                    && tree.get(ots.front()).token == Token::KwOperator)
                {
                    std::string op_name = "operator";
                    for (std::size_t oi = 1; oi < ots.size(); ++oi)
                    {
                        op_name += tree.spelling(ots[oi]);
                    }
                    bool absolute =
                        tree.get(ts[0]).token == Token::ScopeResolution;
                    std::vector<std::string> names;
                    for (std::size_t i = absolute ? 1 : 0;
                         i < ts.size()
                         && tree.get(ts[i]).span.range.begin < op_range.begin;
                         ++i)
                    {
                        if (tree.get(ts[i]).token == Token::Identifier)
                        {
                            names.push_back(tree.identifier(ts[i]));
                        }
                        else if (
                            tree.get(ts[i]).token != Token::ScopeResolution
                        )
                        {
                            fail(
                                Error::Unsupported,
                                "dependent or operator name lookup"
                            );
                        }
                    }
                    auto point    = tree.get(ots.back()).span.range.begin;
                    auto op_names = names;
                    op_names.push_back(op_name);
                    auto res =
                        qualified_lookup(scope, op_names, point, absolute);
                    if (op_name == "operatornew")
                    {
                        auto pl_names = names;
                        pl_names.push_back("@placement-new");
                        auto pl =
                            qualified_lookup(scope, pl_names, point, absolute);
                        if (pl.status == Status::Valid)
                        {
                            if (res.status != Status::Valid)
                            {
                                return pl;
                            }
                            res.symbols.insert(
                                res.symbols.end(),
                                pl.symbols.begin(),
                                pl.symbols.end()
                            );
                        }
                    }
                    return res;
                }
            }
        }
        bool absolute = tree.get(ts[0]).token == Token::ScopeResolution;
        std::vector<std::string> names;
        for (std::size_t i = absolute ? 1 : 0; i < ts.size(); ++i)
        {
            if ((i - (absolute ? 1 : 0)) % 2 == 0)
            {
                if (tree.get(ts[i]).token != Token::Identifier)
                {
                    fail(
                        Error::Unsupported,
                        "dependent or operator name lookup"
                    );
                }
                names.push_back(tree.identifier(ts[i]));
            }
            else if (tree.get(ts[i]).token != Token::ScopeResolution)
            {
                fail(Error::Unsupported, "non-qualified name shape");
            }
        }
        if (tree.get(ts.back()).token != Token::Identifier)
        {
            fail(Error::Unsupported, "incomplete qualified name");
        }
        return qualified_lookup(
            scope,
            names,
            tree.get(ts.back()).span.range.begin,
            absolute
        );
    }

    void Session::publish_reflection(NodeId n, Reflection const& r)
    {
        publish(n, ReflectionKind, st::Value::u64(unsigned(r.kind)));
        if (r.kind == ReflectKind::Type)
        {
            publish(n, ReflectionTarget, st::Value::node(type_node(r.type)));
            if (r.symbol && type_alias_symbols_.contains(r.symbol))
            {
                publish(
                    n,
                    ReflectionAliasTarget,
                    st::Value::node(scopes_.get(r.symbol).syntax)
                );
            }
        }
        else if (
            r.symbol && !reflected_constants_.contains(r.symbol.slot)
            && !data_member_spec_ids_.contains(r.symbol.slot)
        )
        {
            publish(
                n,
                ReflectionTarget,
                st::Value::node(scopes_.get(r.symbol).syntax)
            );
        }
    }

    Session::Reflection Session::reflect(Tree& tree, NodeId n, ScopeId scope)
    {
        Depth depth(*this);
        auto  k = tree.kids(n);
        if (tree.get(n).symbol != "reflect-expression" || k.size() != 2
            || tree.get(k[0]).token != Token::Reflect)
        {
            fail(Error::Conflict, "reflection shape");
        }
        Reflection r{ReflectKind::GlobalScope};
        auto       operand = k[1];
        auto       kind    = tree.get(operand).symbol;
        if (kind == "type-id")
        {
            r = {ReflectKind::Type, type_id(tree, operand, scope)};
            // Alias-template specialization identity is not captured by the
            // underlying type.
            auto ids = tree.collect(
                operand,
                "simple-template-id",
                opt_.max_region_nodes
            );
            if (!ids.empty())
            {
                r.identity_known = false;
                auto cores       = tree.collect(
                    operand,
                    "named-type-core",
                    opt_.max_region_nodes
                );
                if (ids.size() == 1 && cores.size() == 1
                    && tree.get(cores.front()).span.range
                           == tree.get(operand).span.range
                    && types_.record(r.type))
                {
                    auto qualifier =
                        tree.direct(cores.front(), "nested-name-specifier");
                    auto primary = type_template_symbol(
                        tree,
                        ids.front(),
                        scope,
                        qualifier
                    );
                    if (record_templates_.contains(primary))
                    {
                        r.identity_known = true;
                    }
                }
            }
            if (dependent(types_, r.type))
            {
                fail(Error::Unsupported, "dependent reflected type");
            }
        }
        else if (kind == "reflection-name" || kind == "id-expression")
        {
            Lookup lk = lookup_syntax(tree, operand, scope);
            if (lk.status != Status::Valid)
            {
                // Check for reflection of non-static or special member function
                // (`^^S::f`).
                auto ts = tree.tokens(operand, 64);
                if (ts.size() >= 3
                    && tree.get(ts[ts.size() - 2]).token
                           == Token::ScopeResolution
                    && tree.get(ts.back()).token == Token::Identifier)
                {
                    auto                     mname = tree.identifier(ts.back());
                    std::vector<std::string> qnames;
                    bool abs = tree.get(ts[0]).token == Token::ScopeResolution;
                    for (std::size_t qi = abs ? 1 : 0; qi + 2 < ts.size();
                         qi += 2)
                    {
                        if (tree.get(ts[qi]).token == Token::Identifier)
                        {
                            qnames.push_back(tree.identifier(ts[qi]));
                        }
                    }
                    if (!qnames.empty())
                    {
                        auto qr = qualified_lookup(
                            scope,
                            qnames,
                            tree.get(ts[0]).span.range.begin,
                            abs
                        );
                        if (qr.status == Status::Valid && qr.symbols.size() == 1
                            && scopes_.get(qr.symbols[0]).kind
                                   == NameKind::Type)
                        {
                            auto rec_t = scopes_.get(qr.symbols[0]).type;
                            auto mit =
                                record_methods_.find(types_.get(rec_t).entity);
                            if (mit != record_methods_.end())
                            {
                                std::vector<std::uint32_t> matches;
                                for (std::uint32_t mi = 0;
                                     mi < mit->second.size();
                                     ++mi)
                                {
                                    if (mit->second[mi].name == mname)
                                    {
                                        matches.push_back(mi);
                                    }
                                }
                                if (matches.size() == 1)
                                {
                                    r = {
                                        ReflectKind::Method,
                                        rec_t,
                                        {},
                                        true,
                                        matches[0]
                                    };
                                    if (!is_accessible_reflection(
                                            r,
                                            {AccessMode::Current, {}, scope}
                                        ))
                                    {
                                        fail(
                                            Error::Unsupported,
                                            "nonpublic member reflection "
                                            "requires access context"
                                        );
                                    }
                                    publish_reflection(operand, r);
                                    publish_reflection(n, r);
                                    return r;
                                }
                                else if (matches.size() > 1)
                                {
                                    fail(
                                        Error::Ambiguous,
                                        "ambiguous overloaded member reflection"
                                    );
                                }
                            }
                        }
                    }
                }
            }
            auto sym = canonical_variable_template(
                unique_syntax(tree, operand, scope)
            );
            auto& d = scopes_.get(sym);
            if (data_members_.contains(sym))
            {
                auto field = reflected_fields_.find(sym);
                if (field == reflected_fields_.end()
                    || !types_.record(field->second.owner))
                {
                    fail(
                        Error::Unsupported,
                        "member reflection requires completed indexed record"
                    );
                }
                if (!is_accessible_reflection(
                        {ReflectKind::Entity, {}, sym},
                        {AccessMode::Current, {}, scope}
                    ))
                {
                    fail(
                        Error::Unsupported,
                        "nonpublic member reflection requires access context"
                    );
                }
            }
            if (active_packs_.contains(sym) || runtime_packs_.contains(sym)
                || global_packs_.contains(sym)
                || (d.type && dependent(types_, d.type)
                    && d.kind != NameKind::Template))
            {
                fail(Error::Unsupported, "dependent or pack reflection");
            }
            r = d.kind == NameKind::Type
                    ? Reflection{ReflectKind::Type, d.type, sym}
                    : Reflection{ReflectKind::Entity, {}, sym};
            publish(
                operand,
                st::Field(st::Facet::Binding),
                st::Value::node(d.syntax)
            );
            publish_reflection(operand, r);
        }
        else if (tree.get(operand).token != Token::ScopeResolution)
        {
            fail(
                Error::Unsupported,
                "reflection operand outside direct subset"
            );
        }
        publish_reflection(n, r);
        return r;
    }

    bool Session::reflection_equal(Reflection const& a, Reflection const& b)
    {
        if (!a.identity_known || !b.identity_known)
        {
            fail(
                Error::Unsupported,
                "reflection equality requires complete entity identity"
            );
        }
        if (a.kind != b.kind)
        {
            return false;
        }
        if (a.kind == ReflectKind::GlobalScope)
        {
            return true;
        }
        if (a.kind == ReflectKind::Base || a.kind == ReflectKind::Method
            || a.kind == ReflectKind::SpecialMethod
            || a.kind == ReflectKind::Parameter)
        {
            return a.type == b.type && a.symbol == b.symbol
                   && a.sub_index == b.sub_index;
        }
        if (a.kind == ReflectKind::Entity)
        {
            return a.symbol == b.symbol;
        }
        bool aa = a.symbol && type_alias_symbols_.contains(a.symbol),
             bb = b.symbol && type_alias_symbols_.contains(b.symbol);
        if (aa || bb)
        {
            return aa && bb && a.symbol == b.symbol;
        }
        return a.type == b.type;
    }

    Session::Reflection Session::splice(Tree& tree, NodeId n, ScopeId scope)
    {
        Depth depth(*this);
        auto  expr = tree.direct(n, "constant-expression");
        if (!expr)
        {
            fail(Error::Conflict, "splice operand missing");
        }
        auto       core = constraint_core(tree, expr);
        auto       kind = tree.get(core).symbol;
        Reflection r{ReflectKind::GlobalScope};
        if (kind == "reflect-expression")
        {
            r = reflect(tree, core, scope);
            publish_type(core, types_.meta_info());
        }
        else if (
            kind == "id-expression" || kind == "unqualified-id"
            || (kind == "Token" && tree.get(core).token == Token::Identifier)
        )
        {
            auto sym = unique_syntax(tree, core, scope);
            auto it  = reflection_constants_.find(sym);
            if (it == reflection_constants_.end())
            {
                fail(Error::Type, "splice requires a reflection constant");
            }
            r = it->second;
            publish(
                core,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(sym).syntax)
            );
            publish_type(core, scopes_.get(sym).type);
        }
        else
        {
            r = evaluate_reflection(tree, expr, scope);
        }
        publish_reflection(core, r);
        publish_reflection(expr, r);
        publish_reflection(n, r);
        return r;
    }

    ScopeId Session::splice_scope(Tree& tree, NodeId n, ScopeId scope)
    {
        auto part = tree.direct(n, "splice-specifier");
        if (!part)
        {
            fail(
                Error::Unsupported,
                "spliced specialization scope not implemented"
            );
        }
        auto r = splice(tree, part, scope);
        publish_reflection(n, r);
        if (r.kind == ReflectKind::GlobalScope)
        {
            while (scopes_.parent(scope))
            {
                scope = scopes_.parent(scope);
            }
            return scope;
        }
        if (r.kind == ReflectKind::Type)
        {
            auto& t = types_.get(r.type);
            if (t.kind == TypeKind::Record || t.kind == TypeKind::Enum)
            {
                if (auto it = nominal_scopes_.find(t.entity);
                    it != nominal_scopes_.end())
                {
                    return it->second;
                }
            }
            fail(Error::Type, "spliced type does not have a member scope");
        }
        if (r.kind != ReflectKind::Entity || !r.symbol
            || scopes_.get(r.symbol).kind != NameKind::Namespace
            || !scopes_.get(r.symbol).member_scope)
        {
            fail(
                Error::Unsupported,
                "only global, namespace, class, and enum scope splices "
                "supported"
            );
        }
        return scopes_.get(r.symbol).member_scope;
    }

    void Session::associated_namespaces(
        TypeId             type,
        std::set<TypeId>&  visited,
        std::set<ScopeId>& result
    )
    {
        Depth guard(*this);
        type = types_.unqualify(types_.remove_reference(type));
        if (!visited.insert(type).second)
        {
            return;
        }
        auto& t = types_.get(type);
        if (t.kind == TypeKind::Pointer || t.kind == TypeKind::Array)
        {
            associated_namespaces(t.element, visited, result);
            return;
        }
        if (t.kind == TypeKind::Function)
        {
            associated_namespaces(t.element, visited, result);
            for (auto p : t.parameters)
            {
                associated_namespaces(p, visited, result);
            }
            return;
        }
        if (t.kind != TypeKind::Record && t.kind != TypeKind::Enum)
        {
            return;
        }
        if (auto it = nominal_scopes_.find(t.entity);
            it != nominal_scopes_.end())
        {
            auto ns = scopes_.parent(it->second);
            while (ns && scopes_.parent(ns) && !namespace_scopes_.contains(ns))
            {
                ns = scopes_.parent(ns);
            }
            if (ns)
            {
                result.insert(ns);
            }
        }
        if (auto record = types_.record(type))
        {
            for (auto& base : record->bases)
            {
                associated_namespaces(base.type, visited, result);
            }
        }
    }

    void Session::augment_adl(
        Lookup&               ordinary,
        std::string_view      name,
        ByteOffset            point,
        std::span<Expr const> args
    )
    {
        if (ordinary.status != Status::Valid
            && ordinary.status != Status::Invalid)
        {
            require(ordinary.status);
        }
        for (auto id : ordinary.symbols)
        {
            auto& decl = scopes_.get(id);
            if (decl.kind != NameKind::Function && !decl.function_template)
            {
                return;
            }
            if (scopes_.parent(decl.declaring_scope)
                && !namespace_scopes_.contains(decl.declaring_scope))
            {
                return;
            }
        }
        std::set<TypeId>  visited;
        std::set<ScopeId> associated;
        for (auto arg : args)
        {
            associated_namespaces(arg.type, visited, associated);
        }
        std::set<SymbolId> seen(
            ordinary.symbols.begin(),
            ordinary.symbols.end()
        );
        for (auto ns : associated)
        {
            auto qp    = scopes_.watermark_of(ns);
            auto found = scopes_.lookup(ns, name, qp, true, true);
            if (found.status == Status::Invalid)
            {
                continue;
            }
            require(found.status);
            for (auto id : found.symbols)
            {
                auto& d = scopes_.get(id);
                if (d.kind != NameKind::Function && !d.function_template)
                {
                    continue;
                }
                if (seen.insert(id).second)
                {
                    if (ordinary.symbols.size() >= opt_.scopes.lookup_results)
                    {
                        fail(Error::Budget, "ADL candidate budget");
                    }
                    ordinary.symbols.push_back(id);
                }
            }
        }
        // Hidden friends declared inside associated classes (and their bases).
        if (!hidden_friends_.empty())
        {
            for (auto t : visited)
            {
                auto& ty = types_.get(t);
                if (ty.kind != TypeKind::Record)
                {
                    continue;
                }
                auto it = hidden_friends_.find({ty.entity, std::string(name)});
                if (it == hidden_friends_.end())
                {
                    continue;
                }
                for (auto id : it->second)
                {
                    if (seen.insert(id).second)
                    {
                        if (ordinary.symbols.size()
                            >= opt_.scopes.lookup_results)
                        {
                            fail(Error::Budget, "ADL hidden friend budget");
                        }
                        ordinary.symbols.push_back(id);
                    }
                }
            }
        }
        if (!ordinary.symbols.empty())
        {
            ordinary.status = Status::Valid;
        }
    }

    NodeId Session::unwrap_decl(Tree& tree, NodeId n)
    {
        for (std::size_t i = 0; i < opt_.depth; ++i)
        {
            auto s = tree.get(n).symbol;
            if (s != "unit-item" && s != "declaration"
                && s != "name-declaration" && s != "block-declaration"
                && s != "declaration-statement" && s != "special-declaration")
            {
                return n;
            }
            auto k = tree.kids(n);
            if (k.size() != 1)
            {
                fail(
                    Error::Unsupported,
                    "declaration wrapper has unhandled modifiers"
                );
            }
            n = k[0];
        }
        fail(Error::Budget, "declaration wrapper depth");
    }

    TypeId Session::type_id(Tree& tree, NodeId n, ScopeId scope)
    {
        Depth d(*this);
        auto  k = tree.kids(n);
        if (k.empty() || k.size() > 2)
        {
            fail(Error::Unsupported, "unsupported type-id");
        }
        auto spec = specifiers(tree, k[0], scope);
        bool const trailing = spec.automatic && k.size() == 2
            && !tree.collect(k[1], "trailing-return-type", 1).empty();
        if ((spec.automatic || !spec.type) && !trailing)
        {
            fail(Error::Unsupported, "placeholder type-id");
        }
        auto type = trailing
            ? types_.qualify(types_.nominal(TypeKind::Dependent, n), spec.cv)
            : spec.type;
        if (k.size() == 2)
        {
            auto decl = declarator(
                tree,
                tree.unwrap_optional(k[1]),
                type,
                scope,
                trailing,
                true
            );
            if (decl.name_token)
            {
                fail(Error::Conflict, "name in abstract declarator");
            }
            type = decl.type;
        }
        publish_type(n, type);
        return type;
    }

    templates::Argument Session::value_argument(
        Tree&   tree,
        NodeId  n,
        ScopeId scope
    )
    {
        // C++26 reflection NTTP: `&pack...[I]` (pointer to subobject of
        // structured-binding pack)
        {
            auto ts = tree.tokens(n, 64);
            if (ts.size() >= 5 && tree.spelling(ts[0]) == "&"
                && tree.get(ts[1]).token == Token::Identifier
                && tree.get(ts[2]).token == Token::Ellipsis
                && tree.spelling(ts[3]) == "[")
            {
                auto r = lookup(
                    scope,
                    tree.identifier(ts[1]),
                    tree.get(ts[1]).span.range.begin
                );
                if (r.status == Status::Valid && r.symbols.size() == 1)
                {
                    auto it = runtime_packs_.find(r.symbols.front());
                    if (it != runtime_packs_.end()
                        && !it->second.field_names.empty())
                    {
                        auto pidxs = tree.collect(
                            n,
                            "pack-index-expression",
                            opt_.max_region_nodes
                        );
                        if (!pidxs.empty())
                        {
                            auto [ptok, idx_node] =
                                pack_index_parts(tree, pidxs.front());
                            (void)ptok;
                            auto iv =
                                constant_expression(tree, idx_node, scope);
                            if (iv.negative()
                                || iv.bits >= it->second.field_names.size())
                            {
                                fail(
                                    Error::Substitution,
                                    "pack index out of bounds"
                                );
                            }
                            std::string fname =
                                it->second.field_names[std::size_t(iv.bits)];
                            std::string key = "&kAnchor.value." + fname;
                            auto [iit, inserted] =
                                nttp_subobject_ids_.try_emplace(
                                    key,
                                    std::uint64_t(
                                        nttp_subobject_ids_.size() + 1
                                    )
                                );
                            if (inserted)
                            {
                                nttp_subobject_names_.emplace(iit->second, key);
                            }
                            auto ut = types_.builtin(Builtin::ULongLong);
                            return templates::Argument::value_arg(
                                ut,
                                Integer::make(
                                    types_.integral(ut)->format,
                                    iit->second
                                )
                            );
                        }
                    }
                }
            }
        }
        Builder b(opt_.lowering);
        b.immediate_context = true;
        FullExpression full(*this, b);
        auto x = expression(tree, n, scope, b);
        if (types_.get(x.expr.type).kind == TypeKind::MetaInfo)
        {
            auto reg      = meta_reg(b, x);
            full.finish();
            auto r        = evaluate(std::move(b), reg);
            auto identity = intern_reflection(resolve_reflection(r));
            return templates::Argument::meta_arg(types_.meta_info(), identity);
        }
        if (!types_.integral(x.expr.type))
        {
            if (types_.floating(x.expr.type))
            {
                (void)float_width(x.expr.type);
                auto reg = value_reg(b, x);
                full.finish();
                auto r   = evaluate(std::move(b), reg);
                if (r.status != Status::Valid)
                {
                    fail(r.error, r.message.c_str());
                }
                auto fv = std::get_if<Floating>(&r.value);
                if (!fv)
                {
                    fail(
                        Error::Unsupported,
                        "non-floating template argument value"
                    );
                }
                return templates::Argument::float_arg(
                    types_.unqualify(x.expr.type),
                    *fv
                );
            }
            fail(Error::Unsupported, "non-integral template argument");
        }
        auto reg = value_reg(b, x);
        full.finish();
        auto r   = evaluate(std::move(b), reg);
        if (r.status != Status::Valid)
        {
            fail(r.error, r.message.c_str());
        }
        auto v = std::get_if<Integer>(&r.value);
        if (!v)
        {
            fail(Error::Unsupported, "non-integral template argument value");
        }
        return templates::Argument::value_arg(
            types_.unqualify(x.expr.type),
            *v
        );
    }

    void Session::bind_ast_template_arg(
        ScopeId                   inner,
        AstTemplateParam const&   p,
        templates::Argument       a,
        FileId                    file,
        BoundTypes&               bound,
        TypeTemplateBindings&     ttb,
        VariableTemplateBindings& vtb,
        ConceptBindings&          cb
    )
    {
        if (a.kind == templates::ArgKind::Type)
        {
            ScopeId ms{};
            if (auto nit = nominal_scopes_.find(
                    types_.get(types_.unqualify(a.type)).entity
                );
                nit != nominal_scopes_.end())
            {
                ms = nit->second;
            }
            bound.add(scopes_.declare(
                inner,
                {p.name,
                 NameKind::Type,
                 a.type,
                 annotation_node(p.syntax),
                 file,
                 0,
                 ms}
            ));
        }
        else if (a.kind == templates::ArgKind::Value)
        {
            if (types_.floating(a.type))
            {
                bound.add(scopes_.declare(
                    inner,
                    {p.name,
                     NameKind::Variable,
                     types_.qualify(a.type, CV::Const),
                     annotation_node(p.syntax),
                     file,
                     0,
                     {},
                     false,
                     {},
                     {},
                     false,
                     a.float_value}
                ));
            }
            else
            {
                bound.add(scopes_.declare(
                    inner,
                    {p.name,
                     NameKind::Variable,
                     types_.qualify(a.type, CV::Const),
                     annotation_node(p.syntax),
                     file,
                     0,
                     {},
                     false,
                     a.value}
                ));
            }
        }
        else if (a.kind == templates::ArgKind::Meta)
        {
            bound.add(bind_reflection_nttp(
                inner,
                p.name,
                annotation_node(p.syntax),
                file,
                0,
                a
            ));
        }
        else if (a.kind == templates::ArgKind::Template)
        {
            if (variable_template_entities_.contains(a.entity))
            {
                auto local = scopes_.declare(
                    inner,
                    {p.name,
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, p.syntax),
                     annotation_node(p.syntax),
                     file,
                     0}
                );
                vtb.add(local, a);
                bound.add(local);
            }
            else if (concept_entities_.contains(a.entity))
            {
                auto local = scopes_.declare(
                    inner,
                    {p.name,
                     NameKind::Concept,
                     types_.builtin(Builtin::Bool),
                     annotation_node(p.syntax),
                     file,
                     0}
                );
                cb.add(local, a);
                bound.add(local);
            }
            else if (
                auto tit = template_symbol_entities_.find(a.entity);
                tit != template_symbol_entities_.end()
            )
            {
                auto local = scopes_.declare(
                    inner,
                    {p.name,
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, p.syntax),
                     annotation_node(p.syntax),
                     file,
                     0}
                );
                ttb.add(local, tit->second);
                bound.add(local);
            }
            else
            {
                fail(Error::Type, "unresolved template-template argument");
            }
        }
    }

    SymbolId Session::bind_reflection_nttp(
        ScopeId             scope,
        std::string         name,
        NodeId              syntax,
        FileId              file,
        std::uint64_t       point,
        templates::Argument a
    )
    {
        auto r   = nttp_reflection(a);
        auto sym = scopes_.declare(
            scope,
            {std::move(name),
             NameKind::Variable,
             types_.qualify(a.type, CV::Const),
             syntax,
             file,
             point}
        );
        if (!reflection_constants_.emplace(sym, r).second)
        {
            fail(Error::Conflict, "duplicate reflection template binding");
        }
        return sym;
    }

    TypeId Session::materialize_record_instance(
        templates::InstanceId                instance,
        RecordTemplate const&                plan,
        std::span<templates::Argument const> results,
        NodeId                               origin,
        SymbolId                             primary,
        std::vector<templates::Argument>     orig_args
    )
    {
        if (auto it = record_instances_.find(instance);
            it != record_instances_.end())
        {
            return it->second;
        }
        if (results.size() != plan.fields.size())
        {
            fail(Error::Conflict, "record template result arity");
        }
        auto entity = graph_->create(ast::NodeKind::TypeId);
        raw_publish(
            entity,
            st::Field(st::Facet::SyntaxClosed),
            st::Value::boolean(true)
        );
        raw_publish(
            entity,
            st::Field(st::Facet::Binding),
            st::Value::node(origin)
        );
        auto type = types_.nominal(TypeKind::Record, entity);
        std::vector<RecordMember> fields;
        fields.reserve(results.size());
        for (std::size_t j = 0; j < results.size(); ++j)
        {
            auto arg = results[j];
            if (arg.kind != templates::ArgKind::Type || !types_.owns(arg.type))
            {
                fail(Error::Conflict, "invalid class template member result");
            }
            auto field = plan.fields[j];
            auto id    = graph_->create(ast::NodeKind::FieldDeclaration);
            raw_publish(
                id,
                st::Field(st::Facet::SyntaxClosed),
                st::Value::boolean(true)
            );
            raw_publish(
                id,
                st::Field(st::Facet::Binding),
                st::Value::node(field.syntax)
            );
            field.syntax = id;
            field.type   = arg.type;
            fields.push_back(std::move(field));
        }
        auto& layout =
            types_.define_record(type, plan.is_union, std::move(fields));
        if (primary)
        {
            auto& pd     = scopes_.get(primary);
            auto  mscope = scopes_.create(pd.file, pd.declaring_scope, true);
            nominal_scopes_.emplace(entity, mscope);
            reflected_class_scopes_.emplace(mscope, type);
            reflected_record_order_.try_emplace(entity);
            for (auto& field : layout.members)
            {
                auto sym = scopes_.declare(
                    mscope,
                    {field.name,
                     NameKind::Variable,
                     field.type,
                     field.syntax,
                     pd.file,
                     0}
                );
                data_members_.insert(sym);
                reflected_fields_.emplace(
                    sym,
                    ReflectedField{type, field.access, false}
                );
                reflected_record_order_[entity].push_back(sym);
            }
            scopes_.complete_class(mscope);
            scopes_.close(mscope);
            record_specialization_info_.emplace(
                type,
                SpecializationInfo{primary, std::move(orig_args)}
            );
        }
        for (auto& field : layout.members)
        {
            publish_type(field.syntax, field.type);
            if (layout.abi_known)
            {
                publish(
                    field.syntax,
                    MemberOffset,
                    st::Value::u64(field.offset)
                );
            }
            publish(
                field.syntax,
                MemberAccess,
                st::Value::u64(unsigned(field.access))
            );
        }
        if (layout.abi_known)
        {
            publish(entity, RecordSize, st::Value::u64(layout.layout.size));
            publish(
                entity,
                RecordAlignment,
                st::Value::u64(layout.layout.alignment)
            );
        }
        if (plan.attributes.comptime) preferred_types_.insert(entity);
        if (plan.attributes.strict || std::ranges::any_of(layout.members,
                [&](auto const& member) { return comptime_type(member.type); }))
            comptime_types_.insert(entity);
        record_instances_.emplace(instance, type);
        return type;
    }

    std::optional<std::vector<templates::Argument>> Session::
        match_record_pattern(
            RecordSpecialization const& pattern,
            std::span<TypeId const>     actual
        )
    {
        if (pattern.patterns.size() != actual.size())
        {
            return {};
        }
        std::map<NodeId, TypeId> bound;
        for (std::size_t i = 0; i < actual.size(); ++i)
        {
            auto ptype = pattern.patterns[i], atype = actual[i];
            bool done = false;
            for (std::size_t fuel = opt_.depth; fuel; --fuel)
            {
                auto& p = types_.get(ptype);
                auto& a = types_.get(atype);
                if (p.kind == TypeKind::Dependent)
                {
                    if (std::ranges::none_of(
                            pattern.slots,
                            [&](NodeId slot)
                            {
                                return slot == p.entity;
                            }
                        ))
                    {
                        fail(
                            Error::Conflict,
                            "foreign partial specialization slot"
                        );
                    }
                    if (a.kind == TypeKind::Array && p.cv != CV::None)
                    {
                        TypeId elem = atype;
                        while (types_.get(elem).kind == TypeKind::Array)
                        {
                            elem = types_.get(elem).element;
                        }
                        auto elem_cv = types_.get(elem).cv;
                        if (!contains(elem_cv, p.cv))
                        {
                            return {};
                        }
                        auto value          = types_.remove_cv(atype, p.cv);
                        auto [it, inserted] = bound.emplace(p.entity, value);
                        if (!inserted && it->second != value)
                        {
                            return {};
                        }
                        done = true;
                        break;
                    }
                    if (!contains(a.cv, p.cv))
                    {
                        return {};
                    }
                    auto value          = p.cv == CV::None
                                              ? atype
                                              : types_.qualify(
                                                    types_.unqualify(atype),
                                                    CV(unsigned(a.cv) & ~unsigned(p.cv))
                                                );
                    auto [it, inserted] = bound.emplace(p.entity, value);
                    if (!inserted && it->second != value)
                    {
                        return {};
                    }
                    done = true;
                    break;
                }
                if (p.kind != TypeKind::Pointer
                    && p.kind != TypeKind::LReference
                    && p.kind != TypeKind::RReference)
                {
                    if (ptype != atype)
                    {
                        return {};
                    }
                    done = true;
                    break;
                }
                if (p.kind != a.kind || p.cv != a.cv)
                {
                    return {};
                }
                ptype = p.element;
                atype = a.element;
            }
            if (!done)
            {
                fail(Error::Budget, "partial specialization deduction depth");
            }
        }
        std::vector<templates::Argument> result;
        result.reserve(pattern.slots.size());
        for (auto slot : pattern.slots)
        {
            auto it = bound.find(slot);
            if (it == bound.end())
            {
                return {};
            }
            result.push_back(templates::Argument::type_arg(it->second));
        }
        return result;
    }

    std::pair<
        Session::RecordSpecialization const*,
        std::vector<templates::Argument>>
    Session::choose_record_specialization(
        RecordFamily const&     f,
        std::span<TypeId const> args
    )
    {
        RecordSpecialization const*      best = nullptr;
        std::vector<templates::Argument> deduction;
        for (auto& v : f.specializations)
        {
            auto d = match_record_pattern(v, args);
            if (!d)
            {
                continue;
            }
            if (v.slots.empty())
            {
                return {&v, {}};
            }
            if (!best || more_specialized(v, *best))
            {
                best      = &v;
                deduction = std::move(*d);
            }
        }
        if (best)
        {
            for (auto& v : f.specializations)
            {
                if (&v != best && !v.slots.empty()
                    && match_record_pattern(v, args)
                    && !more_specialized(*best, v))
                {
                    fail(
                        Error::Ambiguous,
                        "ambiguous class template partial specialization"
                    );
                }
            }
        }
        return {best, std::move(deduction)};
    }

    void Session::register_record_specialization(
        SymbolId             primary,
        RecordSpecialization candidate
    )
    {
        auto& family = record_families_.at(primary);
        if (!family.type_arity
            || candidate.patterns.size() != family.type_arity)
        {
            fail(
                Error::Unsupported,
                "specialization selection requires fixed type argument arity"
            );
        }
        // A repeated parameter, as in A<T,T>, constrains the arguments.
        if (!candidate.slots.empty()
            && candidate.slots.size() == candidate.patterns.size()
            && std::ranges::all_of(
                candidate.patterns,
                [&](TypeId pt)
                {
                    auto& t = types_.get(pt);
                    return t.kind == TypeKind::Dependent && t.cv == CV::None;
                }
            ))
        {
            fail(
                Error::Type,
                "partial specialization does not specialize any template "
                "arguments"
            );
        }
        for (auto& old : family.specializations)
        {
            if (old.slots.empty() && candidate.slots.empty()
                && old.patterns == candidate.patterns)
            {
                fail(Error::Type, "duplicate explicit specialization");
            }
            if (!old.slots.empty() && !candidate.slots.empty()
                && match_record_pattern(old, candidate.patterns)
                && match_record_pattern(candidate, old.patterns))
            {
                fail(
                    Error::Type,
                    "equivalent partial specialization redeclaration"
                );
            }
        }
        for (auto& prior : family.used)
        {
            if (match_record_pattern(candidate, prior))
            {
                fail(
                    candidate.slots.empty() ? Error::Type : Error::Unsupported,
                    "specialization declared after a matching materialized "
                    "class instance"
                );
            }
        }
        if (family.specializations.size() >= opt_.templates.definitions)
        {
            fail(Error::Budget, "class specialization budget");
        }
        family.specializations.push_back(std::move(candidate));
    }

    SymbolId Session::type_template_symbol(
        Tree&   tree,
        NodeId  id,
        ScopeId scope,
        NodeId  qualifier
    )
    {
        auto name = tree.direct(id, "template-name");
        if (!name)
        {
            fail(Error::Unsupported, "unsupported template-id name");
        }
        if (auto ptn = tree.direct(name, "pack-index-template-name"))
        {
            auto [tok, idx_node] = pack_index_parts(tree, ptn);
            auto psym            = single_name(tree, tok, scope);
            if (!active_packs_.contains(psym))
            {
                fail(
                    Error::Type,
                    "template pack index requires a parameter pack"
                );
            }
            auto  iv  = constant_expression(tree, idx_node, scope);
            auto& vec = active_packs_.at(psym);
            if (iv.negative() || iv.bits >= vec.size())
            {
                fail(Error::Substitution, "template pack index out of bounds");
            }
            auto& a = vec[std::size_t(iv.bits)];
            if (a.kind != templates::ArgKind::Template)
            {
                fail(Error::Type, "pack element does not denote a template");
            }
            return canonical_type_template(
                template_symbol_entities_.at(a.entity)
            );
        }
        auto unwrap_injected = [&](SymbolId s) -> SymbolId
        {
            s = canonical_type_template(s);
            if (s && scopes_.get(s).kind == NameKind::Type
                && scopes_.get(s).type)
            {
                auto ut = types_.unqualify(scopes_.get(s).type);
                if (auto sit = record_specialization_info_.find(ut);
                    sit != record_specialization_info_.end())
                {
                    return canonical_type_template(sit->second.primary);
                }
            }
            return s;
        };
        auto token = tree.simple_identifier(name);
        if (!qualifier)
        {
            return unwrap_injected(single_name(tree, token, scope));
        }
        auto ts = tree.tokens(qualifier, 256);
        if (ts.empty())
        {
            fail(Error::Conflict, "empty template qualifier");
        }
        bool absolute = tree.get(ts.front()).token == Token::ScopeResolution;
        std::vector<std::string> names;
        std::size_t              i = absolute ? 1 : 0;
        for (; i < ts.size(); i += 2)
        {
            if (i + 1 >= ts.size() || tree.get(ts[i]).token != Token::Identifier
                || tree.get(ts[i + 1]).token != Token::ScopeResolution)
            {
                fail(Error::Unsupported, "dependent template qualifier");
            }
            names.push_back(tree.identifier(ts[i]));
        }
        names.push_back(tree.identifier(token));
        auto found = qualified_lookup(
            scope,
            names,
            tree.get(token).span.range.begin,
            absolute
        );
        if (found.status == Status::Invalid)
        {
            fail(Error::Type, "undeclared qualified template");
        }
        require(found.status);
        if (found.symbols.size() != 1)
        {
            fail(Error::Type, "ambiguous qualified template");
        }
        return unwrap_injected(found.symbols.front());
    }

    std::optional<std::vector<std::vector<templates::Argument>>> Session::
        match_ast_class_spec(
            AstClassSpec const&                  spec,
            std::span<templates::Argument const> actual,
            bool                                 check_requires
        )
    {
        SuppressPublish sp_guard(*this);
        if (!spec.arg_list_node)
        {
            return {};
        }
        Tree tree(*graph_, spec.file, opt_.max_region_nodes);
        auto pat_items = argument_items(
            tree,
            spec.arg_list_node,
            "template-argument-list",
            "template-argument"
        );
        if (spec.explicit_spec)
        {
            if (pat_items.size() != actual.size())
            {
                return {};
            }
            for (std::size_t i = 0; i < actual.size(); ++i)
            {
                if (pat_items[i].second)
                {
                    return {};
                }
                auto arg_node = pat_items[i].first;
                if (actual[i].kind == templates::ArgKind::Type)
                {
                    auto tid = tree.direct(arg_node, "type-id");
                    if (!tid)
                    {
                        return {};
                    }
                    if (type_id(tree, tid, spec.scope) != actual[i].type)
                    {
                        return {};
                    }
                }
                else if (actual[i].kind == templates::ArgKind::Value)
                {
                    auto ce = tree.direct(arg_node, "constant-expression");
                    if (!ce)
                    {
                        return {};
                    }
                    auto v = value_argument(tree, ce, spec.scope);
                    if (v.kind != templates::ArgKind::Value
                        || v.value.bits != actual[i].value.bits)
                    {
                        return {};
                    }
                }
                else
                {
                    return {};
                }
            }
            return std::vector<std::vector<templates::Argument>>{};
        }
        // Partial specialization matching (supports single and multi-pack
        // patterns)
        auto pscope = scopes_.create(spec.file, spec.scope);

        struct ClosePScope
        {
            Scopes& s;
            ScopeId id;

            ~ClosePScope()
            {
                s.close(id);
            }
        } close_pscope{scopes_, pscope};

        std::map<NodeId, std::size_t>      param_slot;
        std::map<std::string, std::size_t> type_pack_slot, val_param_slot,
            val_pack_slot, tmpl_param_slot;
        std::map<NodeId, std::size_t> type_pack_entity_slot;
        std::set<NodeId>              allowed_packs;
        for (std::size_t i = 0; i < spec.params.size(); ++i)
        {
            auto& p = spec.params[i];
            if (p.pack)
            {
                if (p.kind == templates::ArgKind::Type)
                {
                    type_pack_slot.emplace(p.name, i);
                    type_pack_entity_slot.emplace(p.syntax, i);
                    allowed_packs.insert(p.syntax);
                    (void)scopes_.declare(
                        pscope,
                        {p.name,
                         NameKind::Type,
                         types_.nominal(TypeKind::Dependent, p.syntax),
                         p.syntax,
                         spec.file,
                         0}
                    );
                }
                else if (p.kind == templates::ArgKind::Value)
                {
                    val_pack_slot.emplace(p.name, i);
                }
            }
            else if (p.kind == templates::ArgKind::Type)
            {
                auto dep = types_.nominal(TypeKind::Dependent, p.syntax);
                param_slot.emplace(p.syntax, i);
                (void)scopes_.declare(
                    pscope,
                    {p.name, NameKind::Type, dep, p.syntax, spec.file, 0}
                );
            }
            else if (p.kind == templates::ArgKind::Value)
            {
                val_param_slot.emplace(p.name, i);
                (void)scopes_.declare(
                    pscope,
                    {p.name,
                     NameKind::Variable,
                     types_.builtin(Builtin::ULongLong),
                     p.syntax,
                     spec.file,
                     0}
                );
            }
            else if (p.kind == templates::ArgKind::Template)
            {
                tmpl_param_slot.emplace(p.name, i);
            }
        }
        // All template parameters are now visible in the pattern. Lookups
        // at the end of this synthetic scope must no longer be pending.
        scopes_.advance_if_open(pscope, std::numeric_limits<ast::ByteOffset>::max());
        std::vector<std::optional<std::vector<templates::Argument>>> bound(
            spec.params.size()
        );
        bool trailing_pack = !pat_items.empty() && pat_items.back().second;
        std::size_t fixed_pat =
            trailing_pack ? pat_items.size() - 1 : pat_items.size();
        bool ok = trailing_pack ? (actual.size() >= fixed_pat)
                                : (pat_items.size() == actual.size());
        ParameterPackContext ppack_ctx(*this, allowed_packs);
        auto bind_slot = [&](std::size_t slot, templates::Argument val) -> bool
        {
            if (bound[slot])
            {
                if (bound[slot]->size() != 1 || (*bound[slot])[0] != val)
                {
                    return false;
                }
                return true;
            }
            bound[slot] = std::vector<templates::Argument>{std::move(val)};
            return true;
        };
        auto bind_pack_slot = [&](std::size_t                      slot,
                                  std::vector<templates::Argument> vals) -> bool
        {
            if (bound[slot])
            {
                if (*bound[slot] != vals)
                {
                    return false;
                }
                return true;
            }
            bound[slot] = std::move(vals);
            return true;
        };
        auto unify_type = [&](auto&& self, TypeId pty, TypeId aty) -> bool
        {
            auto& p = types_.get(pty);
            auto& a = types_.get(aty);
            if (p.kind == TypeKind::Dependent)
            {
                auto it = param_slot.find(p.entity);
                if (it == param_slot.end())
                {
                    return false;
                }
                if (a.kind == TypeKind::Array && p.cv != CV::None)
                {
                    TypeId elem = aty;
                    while (types_.get(elem).kind == TypeKind::Array)
                    {
                        elem = types_.get(elem).element;
                    }
                    if (!contains(types_.get(elem).cv, p.cv))
                    {
                        return false;
                    }
                    return bind_slot(
                        it->second,
                        templates::Argument::type_arg(
                            types_.remove_cv(aty, p.cv)
                        )
                    );
                }
                if (!contains(a.cv, p.cv))
                {
                    return false;
                }
                auto stripped = p.cv == CV::None
                                    ? aty
                                    : types_.qualify(
                                          types_.unqualify(aty),
                                          CV(unsigned(a.cv) & ~unsigned(p.cv))
                                      );
                return bind_slot(
                    it->second,
                    templates::Argument::type_arg(stripped)
                );
            }
            if (p.kind != a.kind || p.cv != a.cv)
            {
                return false;
            }
            if (p.kind == TypeKind::Function)
            {
                if (p.variadic != a.variadic || p.noexcept_ != a.noexcept_)
                {
                    return false;
                }
                if (!self(self, p.element, a.element))
                {
                    return false;
                }
                if (!p.parameters.empty())
                {
                    auto& lp = types_.get(p.parameters.back());
                    if (lp.kind == TypeKind::Dependent
                        && type_pack_entity_slot.contains(lp.entity))
                    {
                        std::size_t fixed_fn = p.parameters.size() - 1;
                        if (a.parameters.size() < fixed_fn)
                        {
                            return false;
                        }
                        for (std::size_t k = 0; k < fixed_fn; ++k)
                        {
                            if (!self(self, p.parameters[k], a.parameters[k]))
                            {
                                return false;
                            }
                        }
                        std::vector<templates::Argument> pack_args;
                        for (std::size_t k = fixed_fn; k < a.parameters.size();
                             ++k)
                        {
                            pack_args.push_back(
                                templates::Argument::type_arg(a.parameters[k])
                            );
                        }
                        return bind_pack_slot(
                            type_pack_entity_slot.at(lp.entity),
                            std::move(pack_args)
                        );
                    }
                }
                if (p.parameters.size() != a.parameters.size())
                {
                    return false;
                }
                for (std::size_t k = 0; k < p.parameters.size(); ++k)
                {
                    if (!self(self, p.parameters[k], a.parameters[k]))
                    {
                        return false;
                    }
                }
                return true;
            }
            if (p.kind == TypeKind::Pointer || p.kind == TypeKind::LReference
                || p.kind == TypeKind::RReference)
            {
                return self(self, p.element, a.element);
            }
            if (p.kind == TypeKind::Array)
            {
                if (p.extent != a.extent)
                {
                    return false;
                }
                return self(self, p.element, a.element);
            }
            return pty == aty;
        };
        auto match_pack_item =
            [&](NodeId                               arg_node,
                std::span<templates::Argument const> rest) -> bool
        {
            auto ts = tree.tokens(arg_node, opt_.max_region_nodes);
            if (ts.size() != 1 || tree.get(ts[0]).token != Token::Identifier)
            {
                return false;
            }
            auto pname = tree.identifier(ts[0]);
            if (auto it = type_pack_slot.find(pname);
                it != type_pack_slot.end())
            {
                for (auto& a : rest)
                {
                    if (a.kind != templates::ArgKind::Type)
                    {
                        return false;
                    }
                }
                return bind_pack_slot(
                    it->second,
                    std::vector<templates::Argument>(rest.begin(), rest.end())
                );
            }
            if (auto it = val_pack_slot.find(pname); it != val_pack_slot.end())
            {
                for (auto& a : rest)
                {
                    if (a.kind != templates::ArgKind::Value)
                    {
                        return false;
                    }
                }
                return bind_pack_slot(
                    it->second,
                    std::vector<templates::Argument>(rest.begin(), rest.end())
                );
            }
            return false;
        };
        std::vector<std::pair<std::size_t, NodeId>> deferred_type_checks;
        for (std::size_t i = 0; ok && i < fixed_pat; ++i)
        {
            if (pat_items[i].second)
            {
                ok = false;
                break;
            }
            auto arg_node = pat_items[i].first;
            if (actual[i].kind == templates::ArgKind::Value)
            {
                auto ts = tree.tokens(arg_node, 64);
                if (ts.size() == 1
                    && tree.get(ts[0]).token == Token::Identifier)
                {
                    if (auto vit = val_param_slot.find(tree.identifier(ts[0]));
                        vit != val_param_slot.end())
                    {
                        if (!bind_slot(vit->second, actual[i]))
                        {
                            ok = false;
                        }
                        continue;
                    }
                }
                try
                {
                    auto ce = tree.direct(arg_node, "constant-expression");
                    auto v  = ce ? value_argument(tree, ce, spec.scope)
                                 : value_argument(tree, arg_node, spec.scope);
                    if (v.kind != templates::ArgKind::Value
                        || v.value.bits != actual[i].value.bits)
                    {
                        ok = false;
                    }
                }
                catch (...)
                {
                    ok = false;
                }
                continue;
            }
            if (actual[i].kind == templates::ArgKind::Type)
            {
                auto tid = tree.direct(arg_node, "type-id");
                if (!tid)
                {
                    auto bare = tree.direct(arg_node, "template-argument-name");
                    if (bare)
                    {
                        auto ts = tree.tokens(bare, opt_.max_region_nodes);
                        if (ts.size() == 1
                            && tree.get(ts[0]).token == Token::Identifier)
                        {
                            auto f = scopes_.lookup(
                                pscope,
                                tree.identifier(ts[0]),
                                std::numeric_limits<ast::ByteOffset>::max(),
                                true
                            );
                            if (f.status == Status::Valid
                                && f.symbols.size() == 1)
                            {
                                auto dt = scopes_.get(f.symbols.front()).type;
                                if (!unify_type(unify_type, dt, actual[i].type))
                                {
                                    ok = false;
                                }
                                continue;
                            }
                        }
                    }
                    ok = false;
                    break;
                }
                auto sids = tree.collect(
                    tid,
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
                    auto sid_r        = tree.get(outer_sid).span.range;
                    bool enclosed_dep = false;
                    for (auto ttn : tree.collect(
                             tid,
                             "typename-specifier",
                             opt_.max_region_nodes
                         ))
                    {
                        auto r = tree.get(ttn).span.range;
                        if (r.begin <= sid_r.begin && r.end() > sid_r.end())
                        {
                            enclosed_dep = true;
                            break;
                        }
                    }
                    if (!enclosed_dep)
                    {
                        for (auto dtn : tree.collect(
                                 tid,
                                 "decltype-specifier",
                                 opt_.max_region_nodes
                             ))
                        {
                            auto r = tree.get(dtn).span.range;
                            if (r.begin <= sid_r.begin
                                && r.end() >= sid_r.end())
                            {
                                enclosed_dep = true;
                                break;
                            }
                        }
                    }
                    if (enclosed_dep)
                    {
                        deferred_type_checks.emplace_back(i, tid);
                        continue;
                    }
                    NodeId qual{};
                    auto   cores = tree.collect(
                        tid,
                        "named-type-core",
                        opt_.max_region_nodes
                    );
                    for (auto c : cores)
                    {
                        if (tree.get(c).span.range.begin <= sid_r.begin
                            && tree.get(c).span.range.end() >= sid_r.end())
                        {
                            qual = tree.direct(c, "nested-name-specifier");
                            break;
                        }
                    }
                    SymbolId pat_sym{};
                    try
                    {
                        pat_sym = type_template_symbol(
                            tree,
                            outer_sid,
                            spec.scope,
                            qual
                        );
                    }
                    catch (...)
                    {
                        pat_sym = {};
                    }
                    auto sp_it = record_specialization_info_.find(
                        types_.unqualify(actual[i].type)
                    );
                    bool matched_ttp = false;
                    if (!qual && !pat_sym
                        && sp_it != record_specialization_info_.end())
                    {
                        auto tname_node =
                            tree.direct(outer_sid, "template-name");
                        auto tname_tok =
                            tname_node ? tree.simple_identifier(tname_node)
                                       : NodeId{};
                        if (tname_tok)
                        {
                            if (auto ttp_it = tmpl_param_slot.find(
                                    tree.identifier(tname_tok)
                                );
                                ttp_it != tmpl_param_slot.end())
                            {
                                auto actual_primary = sp_it->second.primary;
                                if (!template_ids_.contains(actual_primary))
                                {
                                    register_template_entity(
                                        actual_primary,
                                        alloc_template_entity(
                                            actual_primary.slot
                                        )
                                    );
                                }
                                if (!bind_slot(
                                        ttp_it->second,
                                        templates::Argument::template_arg(
                                            template_ids_.at(actual_primary)
                                        )
                                    ))
                                {
                                    ok = false;
                                    break;
                                }
                                matched_ttp = true;
                            }
                        }
                    }
                    std::size_t alias_arg_offset = 0;
                    auto unwrap_alias_primary    = [&](SymbolId s) -> SymbolId
                    {
                        if (sp_it == record_specialization_info_.end())
                        {
                            return s;
                        }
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
                                    auto ats = atree.tokens(
                                        aitems[ai].first,
                                        opt_.max_region_nodes
                                    );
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
                        return s;
                    };
                    auto defer_alias = [&]()
                    {
                        if (!pat_sym)
                        {
                            return true;
                        }
                        if (ast_alias_templates_.contains(pat_sym)
                            || unary_alias_templates_.contains(pat_sym))
                        {
                            return true;
                        }
                        return !ast_class_templates_.contains(pat_sym)
                               && !record_templates_.contains(pat_sym);
                    };
                    if (matched_ttp
                        || (pat_sym
                            && sp_it != record_specialization_info_.end()
                            && unwrap_alias_primary(pat_sym)
                                   == sp_it->second.primary))
                    {
                        auto sub_list =
                            tree.direct(outer_sid, "template-argument-list");
                        auto sub_items =
                            sub_list ? argument_items(
                                           tree,
                                           sub_list,
                                           "template-argument-list",
                                           "template-argument"
                                       )
                                     : std::vector<std::pair<NodeId, bool>>{};
                        bool sub_trailing_pack =
                            !sub_items.empty() && sub_items.back().second;
                        std::size_t sub_fixed = sub_trailing_pack
                                                    ? sub_items.size() - 1
                                                    : sub_items.size();
                        if (alias_arg_offset + sub_fixed
                            > sp_it->second.args.size())
                        {
                            ok = false;
                            break;
                        }
                        auto ttp_trailing_defaults_ok = [&]() -> bool
                        {
                            if (!matched_ttp)
                            {
                                return false;
                            }
                            auto ct_it = ast_class_templates_.find(
                                sp_it->second.primary
                            );
                            if (ct_it == ast_class_templates_.end())
                            {
                                return false;
                            }
                            for (std::size_t k = sub_items.size();
                                 k < ct_it->second.params.size();
                                 ++k)
                            {
                                if (!ct_it->second.params[k].default_syntax
                                    && !ct_it->second.params[k].pack)
                                {
                                    return false;
                                }
                            }
                            return true;
                        };
                        if (!sub_trailing_pack
                            && (matched_ttp || pat_sym == sp_it->second.primary)
                            && sub_items.size() != sp_it->second.args.size()
                            && !ttp_trailing_defaults_ok())
                        {
                            ok = false;
                            break;
                        }
                        for (std::size_t si = 0; ok && si < sub_fixed; ++si)
                        {
                            if (sub_items[si].second)
                            {
                                ok = false;
                                break;
                            }
                            auto& actual_sub =
                                sp_it->second.args[alias_arg_offset + si];
                            auto stid =
                                tree.direct(sub_items[si].first, "type-id");
                            if (stid
                                && actual_sub.kind == templates::ArgKind::Type)
                            {
                                try
                                {
                                    auto psub = type_id(tree, stid, pscope);
                                    if (!unify_type(
                                            unify_type,
                                            psub,
                                            actual_sub.type
                                        ))
                                    {
                                        ok = false;
                                    }
                                }
                                catch (...)
                                {
                                    ok = false;
                                }
                            }
                            else if (
                                actual_sub.kind == templates::ArgKind::Value
                            )
                            {
                                auto sts = tree.tokens(
                                    sub_items[si].first,
                                    opt_.max_region_nodes
                                );
                                if (sts.size() == 1
                                    && tree.get(sts[0]).token
                                           == Token::Identifier
                                    && val_param_slot.contains(
                                        tree.identifier(sts[0])
                                    ))
                                {
                                    if (!bind_slot(
                                            val_param_slot.at(
                                                tree.identifier(sts[0])
                                            ),
                                            actual_sub
                                        ))
                                    {
                                        ok = false;
                                    }
                                }
                                else
                                {
                                    ok = false;
                                }
                            }
                            else
                            {
                                ok = false;
                            }
                        }
                        if (ok && sub_trailing_pack)
                        {
                            auto rest =
                                std::span<templates::Argument const>(
                                    sp_it->second.args
                                )
                                    .subspan(alias_arg_offset + sub_fixed);
                            if (!match_pack_item(sub_items.back().first, rest))
                            {
                                ok = false;
                            }
                        }
                        continue;
                    }
                    else if (defer_alias())
                    {
                        deferred_type_checks.emplace_back(i, tid);
                        continue;
                    }
                    else
                    {
                        ok = false;
                        break;
                    }
                }
                auto ts              = tree.tokens(tid, opt_.max_region_nodes);
                // In T C::* both the member type and the owning class are
                // deduced. A dependent owner cannot yet form a concrete
                // member-pointer type through the normal declarator path.
                if (ts.size() == 4 && tree.get(ts[0]).token == Token::Identifier
                    && tree.get(ts[1]).token == Token::Identifier
                    && tree.spelling(ts[2]) == "::" && tree.spelling(ts[3]) == "*")
                {
                    auto const& member = types_.get(actual[i].type);
                    if (member.kind != TypeKind::MemberPointer || member.cv != CV::None)
                    {
                        ok = false;
                        break;
                    }
                    auto owner = types_.nominal(TypeKind::Record, member.entity);
                    auto match_name = [&](NodeId name, TypeId type) {
                        auto found = scopes_.lookup(pscope, tree.identifier(name),
                            std::numeric_limits<ast::ByteOffset>::max(), true);
                        return found.status == Status::Valid && found.symbols.size() == 1
                            && unify_type(unify_type, scopes_.get(found.symbols.front()).type, type);
                    };
                    ok = match_name(ts[0], member.element) && match_name(ts[1], owner);
                    if (!ok)
                        break;
                    continue;
                }
                bool matched_dep_arr = false;
                for (std::size_t k = 0; k + 2 < ts.size(); ++k)
                {
                    if (tree.get(ts[k]).token == Token::LeftBracket
                        && tree.get(ts[k + 1]).token == Token::Identifier
                        && tree.get(ts[k + 2]).token == Token::RightBracket)
                    {
                        if (auto vit =
                                val_param_slot.find(tree.identifier(ts[k + 1]));
                            vit != val_param_slot.end())
                        {
                            auto& at = types_.get(actual[i].type);
                            if (at.kind != TypeKind::Array || at.extent == 0)
                            {
                                ok              = false;
                                matched_dep_arr = true;
                                break;
                            }
                            auto u = size_type();
                            if (!bind_slot(
                                    vit->second,
                                    templates::Argument::value_arg(
                                        u,
                                        Integer::make(
                                            types_.integral(u)->format,
                                            at.extent
                                        )
                                    )
                                ))
                            {
                                ok              = false;
                                matched_dep_arr = true;
                                break;
                            }
                            if (k == 1
                                && tree.get(ts[0]).token == Token::Identifier)
                            {
                                auto f = scopes_.lookup(
                                    pscope,
                                    tree.identifier(ts[0]),
                                    std::numeric_limits<ast::ByteOffset>::max(),
                                    true
                                );
                                if (f.status == Status::Valid
                                    && f.symbols.size() == 1)
                                {
                                    if (!unify_type(
                                            unify_type,
                                            scopes_.get(f.symbols.front()).type,
                                            at.element
                                        ))
                                    {
                                        ok = false;
                                    }
                                }
                                else
                                {
                                    ok = false;
                                }
                            }
                            else
                            {
                                ok = false;
                            }
                            matched_dep_arr = true;
                            break;
                        }
                    }
                }
                if (matched_dep_arr)
                {
                    continue;
                }
                try
                {
                    auto pty = type_id(tree, tid, pscope);
                    if (!unify_type(unify_type, pty, actual[i].type))
                    {
                        ok = false;
                    }
                }
                catch (...)
                {
                    if (!tree.collect(
                                 tid,
                                 "typename-specifier",
                                 opt_.max_region_nodes
                        )
                             .empty()
                        || !tree.collect(
                                    tid,
                                    "decltype-specifier",
                                    opt_.max_region_nodes
                        )
                                .empty())
                    {
                        deferred_type_checks.emplace_back(i, tid);
                    }
                    else
                    {
                        ok = false;
                    }
                }
            }
        }
        if (ok && trailing_pack)
        {
            if (!match_pack_item(
                    pat_items.back().first,
                    actual.subspan(fixed_pat)
                ))
            {
                ok = false;
            }
        }
        if (!ok)
        {
            return {};
        }
        std::vector<std::vector<templates::Argument>> deduced;
        deduced.reserve(bound.size());
        for (auto& b : bound)
        {
            if (!b)
            {
                return {};
            }
            deduced.push_back(std::move(*b));
        }
        bool has_param_tc = std::ranges::any_of(
            spec.params,
            [](AstTemplateParam const& sp)
            {
                return bool(sp.type_constraint);
            }
        );
        if (!deferred_type_checks.empty()
            || (check_requires && (spec.requires_clause || has_param_tc)))
        {
            auto rscope = scopes_.create(spec.file, spec.scope);

            struct CloseRScope
            {
                Scopes& s;
                ScopeId id;

                ~CloseRScope()
                {
                    s.close(id);
                }
            } close_rscope{scopes_, rscope};

            BoundTypes               rbound(*this);
            PackBindings             rpacks(*this);
            TypeTemplateBindings     rttb(*this);
            VariableTemplateBindings rvtb(*this);
            ConceptBindings          rcb(*this);
            for (std::size_t i = 0; i < spec.params.size(); ++i)
            {
                auto& sp = spec.params[i];
                if (sp.pack)
                {
                    auto dep =
                        (sp.kind == templates::ArgKind::Type
                         || sp.kind == templates::ArgKind::Template)
                            ? types_.nominal(TypeKind::Dependent, sp.syntax)
                            : types_.builtin(Builtin::ULongLong);
                    auto nk   = sp.kind == templates::ArgKind::Type
                                    ? NameKind::Type
                                : sp.kind == templates::ArgKind::Template
                                    ? NameKind::Template
                                    : NameKind::Variable;
                    auto psym = scopes_.declare(
                        rscope,
                        {sp.name, nk, dep, sp.syntax, spec.file, 0}
                    );
                    rpacks.add(psym, deduced[i]);
                }
                else if (!deduced[i].empty())
                {
                    bind_ast_template_arg(
                        rscope,
                        sp,
                        deduced[i].front(),
                        spec.file,
                        rbound,
                        rttb,
                        rvtb,
                        rcb
                    );
                }
            }
            for (auto [idx, dtid] : deferred_type_checks)
            {
                try
                {
                    auto eval_ty = type_id(tree, dtid, rscope);
                    if (eval_ty != actual[idx].type)
                    {
                        return {};
                    }
                }
                catch (...)
                {
                    return {};
                }
            }
            if (check_requires && has_param_tc)
            {
                for (std::size_t i = 0; i < spec.params.size(); ++i)
                {
                    auto& sp = spec.params[i];
                    if (!sp.type_constraint)
                    {
                        continue;
                    }
                    try
                    {
                        auto cname =
                            tree.direct(sp.type_constraint, "concept-name");
                        if (!cname)
                        {
                            return {};
                        }
                        SymbolId csym{};
                        if (auto nns = tree.direct(
                                sp.type_constraint,
                                "nested-name-specifier"
                            ))
                        {
                            std::vector<std::string> qns;
                            auto                     nts = tree.tokens(nns, 32);
                            bool                     abs =
                                (!nts.empty()
                                 && tree.get(nts[0]).token
                                        == Token::ScopeResolution);
                            for (auto t : nts)
                            {
                                if (tree.get(t).token == Token::Identifier)
                                {
                                    qns.push_back(tree.identifier(t));
                                }
                            }
                            qns.push_back(
                                tree.identifier(tree.simple_identifier(cname))
                            );
                            auto qr = qualified_lookup(
                                rscope,
                                qns,
                                tree.get(sp.type_constraint).span.range.begin,
                                abs
                            );
                            if (qr.status != Status::Valid
                                || qr.symbols.size() != 1)
                            {
                                return {};
                            }
                            csym = qr.symbols.front();
                        }
                        else
                        {
                            csym = single_name(
                                tree,
                                tree.simple_identifier(cname),
                                rscope
                            );
                        }
                        csym = canonical_concept(csym);
                        if (!concepts_.contains(csym))
                        {
                            return {};
                        }
                        auto extra = explicit_template_arguments(
                            tree,
                            sp.type_constraint,
                            rscope
                        );
                        for (auto& da : deduced[i])
                        {
                            auto cargs = extra;
                            cargs.insert(cargs.begin(), da);
                            if (!evaluate_concept(csym, std::move(cargs)))
                            {
                                return {};
                            }
                        }
                    }
                    catch (...)
                    {
                        return {};
                    }
                }
            }
            if (check_requires && spec.requires_clause)
            {
                try
                {
                    if (!satisfies_constraint(
                            tree,
                            spec.requires_clause,
                            rscope
                        ))
                    {
                        return {};
                    }
                }
                catch (...)
                {
                    return {};
                }
            }
        }
        return deduced;
    }

    TypeId Session::instantiate_ast_class(
        SymbolId                         sym,
        std::vector<templates::Argument> args
    )
    {
        for (auto& a : args)
        {
            if (a.kind == templates::ArgKind::Type && dependent(types_, a.type))
            {
                fail(Error::Unsupported, "dependent template argument");
            }
        }
        auto&          tmpl = ast_class_templates_.at(sym);
        Tree           def_tree(*graph_, tmpl.file, opt_.max_region_nodes);
        DiagFrameGuard diag_frame(
            *this,
            to_diag_span(def_tree, tmpl.origin),
            "in instantiation of class template '" + scopes_.get(sym).name + "'"
        );
        // Fill default template arguments & normalize NTTP values to declared
        // parameter type (e.g. int 0 -> size_t 0)
        bool        has_pack = !tmpl.params.empty() && tmpl.params.back().pack;
        std::size_t fixed    = tmpl.params.size() - std::size_t(has_pack);
        {
            SuppressPublish sp_guard(*this);
            auto            dscope = scopes_.create(tmpl.file, tmpl.scope);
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
                auto& p = tmpl.params[i];
                if (i >= args.size())
                {
                    if (!p.default_syntax)
                    {
                        fail(Error::Type, "missing class template argument");
                    }
                    auto dfile = graph_->info(p.default_syntax).file;
                    if (dfile == tmpl.file)
                    {
                        if (p.kind == templates::ArgKind::Type)
                        {
                            args.push_back(
                                templates::Argument::type_arg(
                                    type_id(def_tree, p.default_syntax, dscope)
                                )
                            );
                        }
                        else
                        {
                            args.push_back(value_argument(
                                def_tree,
                                p.default_syntax,
                                dscope
                            ));
                        }
                    }
                    else
                    {
                        Tree alt_tree(*graph_, dfile, opt_.max_region_nodes);
                        if (p.kind == templates::ArgKind::Type)
                        {
                            args.push_back(
                                templates::Argument::type_arg(
                                    type_id(alt_tree, p.default_syntax, dscope)
                                )
                            );
                        }
                        else
                        {
                            args.push_back(value_argument(
                                alt_tree,
                                p.default_syntax,
                                dscope
                            ));
                        }
                    }
                }
                auto& a = args[i];
                if (p.kind == templates::ArgKind::Value
                    && a.kind == templates::ArgKind::Value && p.type_spec)
                {
                    try
                    {
                        auto ps = specifiers(def_tree, p.type_spec, dscope);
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
                        {p.name, NameKind::Type, a.type, p.syntax, tmpl.file, 0}
                    ));
                }
                else if (a.kind == templates::ArgKind::Value)
                {
                    bound.add(scopes_.declare(
                        dscope,
                        {p.name,
                         NameKind::Variable,
                         types_.qualify(a.type, CV::Const),
                         p.syntax,
                         tmpl.file,
                         0,
                         {},
                         false,
                         a.value}
                    ));
                }
            }
            if (has_pack && tmpl.params.back().kind == templates::ArgKind::Value
                && tmpl.params.back().type_spec)
            {
                try
                {
                    auto ps = specifiers(
                        def_tree,
                        tmpl.params.back().type_spec,
                        dscope
                    );
                    if (!ps.automatic && ps.type)
                    {
                        if (auto fmt = types_.integral(ps.type))
                        {
                            for (std::size_t i = fixed; i < args.size(); ++i)
                            {
                                if (args[i].kind == templates::ArgKind::Value)
                                {
                                    args[i] = templates::Argument::value_arg(
                                        types_.unqualify(ps.type),
                                        args[i].value.cast(fmt->format)
                                    );
                                }
                            }
                        }
                    }
                }
                catch (...)
                {}
            }
        }
        auto key = std::pair{sym, args};
        if (auto it = ast_class_instances_.find(key);
            it != ast_class_instances_.end())
        {
            return it->second;
        }

        // Choose best matching explicit or partial specialization
        auto ast_spec_at_least_as_specialized =
            [&](AstClassSpec const& a, AstClassSpec const& b) -> bool
        {
            if (!a.arg_list_node || !b.arg_list_node)
            {
                return false;
            }
            Tree atree(*graph_, a.file, opt_.max_region_nodes);
            auto a_items = argument_items(
                atree,
                a.arg_list_node,
                "template-argument-list",
                "template-argument"
            );
            auto sscope = scopes_.create(a.file, a.scope);
            scopes_.set_allow_late_decl(sscope, true);
            struct CloseSScope
            {
                Scopes& s;
                ScopeId id;
                ~CloseSScope()
                {
                    s.close(id);
                }
            } close_sscope{scopes_, sscope};
            std::vector<TypeId> dummy_types;
            std::uint64_t       next_dummy_val = 0x51a70000ULL;
            for (auto& p : a.params)
            {
                if (p.pack)
                {
                    continue;
                }
                if (p.kind == templates::ArgKind::Type && !p.name.empty())
                {
                    auto dt = types_.nominal(TypeKind::Record, p.syntax);
                    dummy_types.push_back(dt);
                    (void)scopes_.declare(
                        sscope,
                        {p.name, NameKind::Type, dt, p.syntax, a.file, 0}
                    );
                }
                else if (p.kind == templates::ArgKind::Value && !p.name.empty())
                {
                    TypeId vt = types_.builtin(Builtin::LongLong);
                    if (p.type_spec)
                    {
                        try
                        {
                            auto ps = specifiers(atree, p.type_spec, sscope);
                            if (!ps.automatic && ps.type
                                && types_.integral(ps.type))
                            {
                                vt = types_.unqualify(ps.type);
                            }
                        }
                        catch (...)
                        {}
                    }
                    auto fmt = types_.integral(vt)->format;
                    auto val = Integer::make(fmt, next_dummy_val++);
                    (void)scopes_.declare(
                        sscope,
                        {p.name,
                         NameKind::Variable,
                         types_.qualify(vt, CV::Const),
                         p.syntax,
                         a.file,
                         0,
                         {},
                         false,
                         val}
                    );
                }
            }
            std::vector<templates::Argument> synth;
            for (auto [an, is_pack] : a_items)
            {
                if (is_pack)
                {
                    synth.push_back(
                        templates::Argument::type_arg(
                            types_.nominal(TypeKind::Record, an)
                        )
                    );
                    continue;
                }
                if (auto tid = atree.direct(an, "type-id"))
                {
                    try
                    {
                        synth.push_back(
                            templates::Argument::type_arg(
                                type_id(atree, tid, sscope)
                            )
                        );
                        continue;
                    }
                    catch (...)
                    {}
                }
                if (auto cexpr = atree.direct(an, "constant-expression"))
                {
                    try
                    {
                        synth.push_back(value_argument(atree, cexpr, sscope));
                        continue;
                    }
                    catch (...)
                    {}
                }
                if (auto bare = atree.direct(an, "template-argument-name"))
                {
                    auto ts = atree.tokens(bare, 8);
                    if (ts.size() == 1
                        && atree.get(ts[0]).token == Token::Identifier)
                    {
                        auto lr = lookup(
                            sscope,
                            atree.identifier(ts[0]),
                            atree.get(ts[0]).span.range.begin
                        );
                        if (lr.status == Status::Valid
                            && lr.symbols.size() == 1)
                        {
                            auto& d = scopes_.get(lr.symbols.front());
                            if (d.kind == NameKind::Type)
                            {
                                synth.push_back(
                                    templates::Argument::type_arg(d.type)
                                );
                                continue;
                            }
                            if (d.kind == NameKind::Variable && d.constant)
                            {
                                synth.push_back(
                                    templates::Argument::value_arg(
                                        types_.unqualify(d.type),
                                        *d.constant
                                    )
                                );
                                continue;
                            }
                        }
                    }
                }
                synth.push_back(
                    templates::Argument::type_arg(
                        types_.nominal(TypeKind::Record, an)
                    )
                );
            }
            return bool(match_ast_class_spec(b, synth, false));
        };
        AstClassSpec const*                           chosen_spec = nullptr;
        std::vector<std::vector<templates::Argument>> spec_args;
        for (auto& sp : tmpl.specs)
        {
            if (auto matched = match_ast_class_spec(sp, args))
            {
                if (sp.explicit_spec)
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
                bool sp_beats_best =
                    ast_spec_at_least_as_specialized(sp, *chosen_spec);
                bool best_beats_sp =
                    ast_spec_at_least_as_specialized(*chosen_spec, sp);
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
                if ((sp_beats_best && !best_beats_sp)
                    || (sp_beats_best == best_beats_sp && !has_tc(*chosen_spec)
                        && has_tc(sp)))
                {
                    chosen_spec = &sp;
                    spec_args   = std::move(*matched);
                }
            }
        }
        NodeId sel_record =
            chosen_spec ? chosen_spec->record_node : tmpl.record_node;
        ScopeId     sel_scope = chosen_spec ? chosen_spec->scope : tmpl.scope;
        FileId      sel_file  = chosen_spec ? chosen_spec->file : tmpl.file;
        auto const& sel_params =
            chosen_spec ? chosen_spec->params : tmpl.params;
        if (!sel_record)
        {
            fail(Error::Type, "instantiation of undefined class template");
        }

        Tree tree(*graph_, sel_file, opt_.max_region_nodes);
        auto entity = graph_->create(ast::NodeKind::TypeId);
        raw_publish(
            entity,
            st::Field(st::Facet::SyntaxClosed),
            st::Value::boolean(true)
        );
        raw_publish(
            entity,
            st::Field(st::Facet::Binding),
            st::Value::node(sel_record)
        );
        auto pre_type = types_.nominal(TypeKind::Record, entity);
        if (auto attrs = type_attributes_.find(sel_record);
            attrs != type_attributes_.end())
        {
            if (attrs->second.comptime) preferred_types_.insert(entity);
            if (attrs->second.strict) comptime_types_.insert(entity);
        }
        ast_class_instances_.emplace(key, pre_type);
        record_specialization_info_.emplace(
            pre_type,
            SpecializationInfo{sym, args}
        );
        if (!tree.collect(
                     sel_record,
                     "static_assert-declaration",
                     opt_.max_region_nodes
            )
                 .empty())
        {
            lazy_ast_classes_.emplace(
                entity,
                PendingClassCompletion{
                    pre_type,
                    sel_record,
                    chosen_spec ? chosen_spec->origin : tmpl.origin,
                    sel_scope,
                    sel_file,
                    sel_params,
                    args,
                    spec_args,
                    chosen_spec != nullptr
                }
            );
            return pre_type;
        }
        instantiate_pending_class(
            {pre_type,
             sel_record,
             chosen_spec ? chosen_spec->origin : tmpl.origin,
             sel_scope,
             sel_file,
             sel_params,
             args,
             spec_args,
             chosen_spec != nullptr}
        );
        return pre_type;
    }

    void Session::instantiate_pending_class(PendingClassCompletion const& p)
    {
        auto entity = types_.get(p.pre_type).entity;
        if (types_.record(p.pre_type))
        {
            return;
        }
        Tree        tree(*graph_, p.sel_file, opt_.max_region_nodes);
        std::string cname = "<class-template>";
        if (auto rit = record_specialization_info_.find(p.pre_type);
            rit != record_specialization_info_.end())
        {
            cname = scopes_.get(rit->second.primary).name;
        }
        DiagFrameGuard diag_frame(
            *this,
            to_diag_span(tree, p.origin),
            "in completion of class template '" + cname + "'"
        );
        auto inst_scope         = scopes_.create(p.sel_file, p.sel_scope);
        auto pre_members        = scopes_.create(p.sel_file, inst_scope);
        nominal_scopes_[entity] = pre_members;

        AnnotationContext ctx{entity, tree.get(p.origin).span};
        ctx.nodes.emplace(p.sel_record, entity);
        for (auto& sp : p.sel_params)
        {
            ctx.parameter_names.insert(sp.name);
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

        BoundTypes               bound(*this);
        PackBindings             pack_bindings(*this);
        TypeTemplateBindings     ttb(*this);
        VariableTemplateBindings vtb(*this);
        ConceptBindings          cb(*this);
        for (std::size_t i = 0; i < p.sel_params.size(); ++i)
        {
            auto& sp = p.sel_params[i];
            if (sp.pack)
            {
                std::span<templates::Argument const> rest =
                    p.chosen_spec
                        ? (i < p.spec_args.size()
                               ? std::span<templates::Argument const>(
                                     p.spec_args[i]
                                 )
                               : std::span<templates::Argument const>{})
                        : std::span<templates::Argument const>(p.args).subspan(
                              std::min(i, p.args.size())
                          );
                auto dep  = (sp.kind == templates::ArgKind::Type
                             || sp.kind == templates::ArgKind::Template)
                                ? types_.nominal(TypeKind::Dependent, sp.syntax)
                                : types_.builtin(Builtin::ULongLong);
                auto nk   = sp.kind == templates::ArgKind::Type ? NameKind::Type
                            : sp.kind == templates::ArgKind::Template
                                ? NameKind::Template
                                : NameKind::Variable;
                auto psym = scopes_.declare(
                    inst_scope,
                    {sp.name,
                     nk,
                     dep,
                     annotation_node(sp.syntax),
                     p.sel_file,
                     0}
                );
                pack_bindings.add(psym, rest);
                scope_packs_[inst_scope].emplace_back(
                    psym,
                    std::vector<templates::Argument>(rest.begin(), rest.end())
                );
                continue;
            }
            templates::Argument a{};
            if (p.chosen_spec)
            {
                if (i >= p.spec_args.size() || p.spec_args[i].empty())
                {
                    break;
                }
                a = p.spec_args[i].front();
            }
            else
            {
                if (i >= p.args.size())
                {
                    break;
                }
                a = p.args[i];
            }
            bind_ast_template_arg(
                inst_scope,
                sp,
                a,
                p.sel_file,
                bound,
                ttb,
                vtb,
                cb
            );
        }
        auto prev_inst_scope   = active_ast_inst_scope_;
        active_ast_inst_scope_ = inst_scope;
        (void)record_declaration(
            tree,
            p.sel_record,
            inst_scope,
            p.pre_type,
            pre_members
        );
        active_ast_inst_scope_ = prev_inst_scope;
        if (last_record_deferred_)
        {
            last_record_deferred_ = false;
            scopes_.close(inst_scope);
            pending_class_completions_.push_back(p);
            return;
        }
        if (!p.chosen_spec)
        {
            if (auto rit = record_specialization_info_.find(p.pre_type);
                rit != record_specialization_info_.end())
            {
                if (auto ct_it = ast_class_templates_.find(rit->second.primary);
                    ct_it != ast_class_templates_.end()
                    && !ct_it->second.out_of_line_members.empty())
                {
                    auto ooms       = ct_it->second.out_of_line_members;
                    auto owner_name = scopes_.get(rit->second.primary).name;
                    for (auto& oom : ooms)
                    {
                        Tree oom_tree(*graph_, oom.file, opt_.max_region_nodes);
                        auto oom_scope = scopes_.create(oom.file, pre_members);
                        {
                            BoundTypes               obound(*this);
                            PackBindings             opack(*this);
                            TypeTemplateBindings     ottb(*this);
                            VariableTemplateBindings ovtb(*this);
                            ConceptBindings          ocb(*this);
                            for (std::size_t i = 0; i < oom.params.size(); ++i)
                            {
                                auto& op = oom.params[i];
                                if (op.pack)
                                {
                                    std::span<templates::Argument const> rest =
                                        std::span<templates::Argument const>(
                                            p.args
                                        )
                                            .subspan(
                                                std::min(i, p.args.size())
                                            );
                                    auto dep =
                                        (op.kind == templates::ArgKind::Type
                                         || op.kind
                                                == templates::ArgKind::Template)
                                            ? types_.nominal(
                                                  TypeKind::Dependent,
                                                  op.syntax
                                              )
                                            : types_.builtin(
                                                  Builtin::ULongLong
                                              );
                                    auto nk =
                                        op.kind == templates::ArgKind::Type
                                            ? NameKind::Type
                                        : op.kind
                                                == templates::ArgKind::Template
                                            ? NameKind::Template
                                            : NameKind::Variable;
                                    auto psym = scopes_.declare(
                                        oom_scope,
                                        {op.name,
                                         nk,
                                         dep,
                                         annotation_node(op.syntax),
                                         oom.file,
                                         0}
                                    );
                                    opack.add(psym, rest);
                                    scope_packs_[oom_scope].emplace_back(
                                        psym,
                                        std::vector<templates::Argument>(
                                            rest.begin(),
                                            rest.end()
                                        )
                                    );
                                    continue;
                                }
                                if (i >= p.args.size())
                                {
                                    break;
                                }
                                bind_ast_template_arg(
                                    oom_scope,
                                    op,
                                    p.args[i],
                                    oom.file,
                                    obound,
                                    ottb,
                                    ovtb,
                                    ocb
                                );
                            }
                            active_ast_inst_scope_ = oom_scope;
                            compile_out_of_line_member(
                                oom_tree,
                                oom.fn_node,
                                p.pre_type,
                                owner_name,
                                oom_scope,
                                false,
                                false
                            );
                            active_ast_inst_scope_ = prev_inst_scope;
                        }
                        scopes_.close(oom_scope);
                    }
                }
            }
        }
        if (!last_record_kept_inst_scope_)
        {
            scopes_.close(inst_scope);
        }
        last_record_kept_inst_scope_ = false;
    }

    bool Session::ensure_complete_record(TypeId t)
    {
        if (!t || !types_.owns(t))
        {
            return false;
        }
        t = types_.unqualify(t);
        if (types_.get(t).kind != TypeKind::Record)
        {
            return false;
        }
        if (types_.record(t))
        {
            return true;
        }
        auto entity = types_.get(t).entity;
        auto it     = lazy_ast_classes_.find(entity);
        if (it == lazy_ast_classes_.end())
        {
            return false;
        }
        auto p = std::move(it->second);
        lazy_ast_classes_.erase(it);
        instantiate_pending_class(p);
        return bool(types_.record(t));
    }

    void Session::flush_deferred_classes()
    {
        if (flushing_deferred_)
        {
            return;
        }
        flushing_deferred_ = true;

        struct FlushGuard
        {
            bool& f;

            ~FlushGuard()
            {
                f = false;
            }
        } fguard{flushing_deferred_};

        SuppressPublish sp_guard(*this);
        // Phase 1: Complete deferred class template layouts (e.g. `pair<string,
        // Value>` now that `Value` is complete).
        bool progress = true;
        while (progress && !pending_class_completions_.empty())
        {
            progress = false;
            std::vector<PendingClassCompletion> remaining;
            auto batch = std::move(pending_class_completions_);
            pending_class_completions_.clear();
            for (auto& p : batch)
            {
                if (types_.record(p.pre_type))
                {
                    progress = true;
                    continue;
                }
                Tree tree(*graph_, p.sel_file, opt_.max_region_nodes);
                auto entity      = types_.get(p.pre_type).entity;
                auto inst_scope  = scopes_.create(p.sel_file, p.sel_scope);
                auto pre_members = scopes_.create(p.sel_file, inst_scope);
                nominal_scopes_[entity] = pre_members;
                auto aroot = graph_->create_annotation();
                AnnotationContext ctx{aroot, tree.get(p.origin).span};
                ctx.nodes.emplace(p.sel_record, entity);
                for (auto& sp : p.sel_params)
                {
                    ctx.parameter_names.insert(sp.name);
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
                BoundTypes   bound(*this);
                PackBindings pack_bindings(*this);
                for (std::size_t i = 0; i < p.sel_params.size(); ++i)
                {
                    auto& sp = p.sel_params[i];
                    if (sp.pack)
                    {
                        std::span<templates::Argument const> rest =
                            p.chosen_spec
                                ? (i < p.spec_args.size()
                                       ? std::span<templates::Argument const>(
                                             p.spec_args[i]
                                         )
                                       : std::span<templates::Argument const>{})
                                : std::span<templates::Argument const>(p.args)
                                      .subspan(std::min(i, p.args.size()));
                        auto dep =
                            sp.kind == templates::ArgKind::Type
                                ? types_.nominal(TypeKind::Dependent, sp.syntax)
                                : types_.builtin(Builtin::ULongLong);
                        auto psym = scopes_.declare(
                            inst_scope,
                            {sp.name,
                             sp.kind == templates::ArgKind::Type
                                 ? NameKind::Type
                                 : NameKind::Variable,
                             dep,
                             annotation_node(sp.syntax),
                             p.sel_file,
                             0}
                        );
                        pack_bindings.add(psym, rest);
                        scope_packs_[inst_scope].emplace_back(
                            psym,
                            std::vector<templates::Argument>(
                                rest.begin(),
                                rest.end()
                            )
                        );
                        continue;
                    }
                    templates::Argument a{};
                    if (p.chosen_spec)
                    {
                        if (i >= p.spec_args.size() || p.spec_args[i].empty())
                        {
                            break;
                        }
                        a = p.spec_args[i].front();
                    }
                    else
                    {
                        if (i >= p.args.size())
                        {
                            break;
                        }
                        a = p.args[i];
                    }
                    if (a.kind == templates::ArgKind::Type)
                    {
                        bound.add(scopes_.declare(
                            inst_scope,
                            {sp.name,
                             NameKind::Type,
                             a.type,
                             annotation_node(sp.syntax),
                             p.sel_file,
                             0}
                        ));
                    }
                    else if (a.kind == templates::ArgKind::Value)
                    {
                        bound.add(scopes_.declare(
                            inst_scope,
                            {sp.name,
                             NameKind::Variable,
                             types_.qualify(a.type, CV::Const),
                             annotation_node(sp.syntax),
                             p.sel_file,
                             0,
                             {},
                             false,
                             a.value}
                        ));
                    }
                    else if (a.kind == templates::ArgKind::Meta)
                    {
                        bound.add(bind_reflection_nttp(
                            inst_scope,
                            sp.name,
                            annotation_node(sp.syntax),
                            p.sel_file,
                            0,
                            a
                        ));
                    }
                }
                auto prev_inst         = active_ast_inst_scope_;
                active_ast_inst_scope_ = inst_scope;
                (void)record_declaration(
                    tree,
                    p.sel_record,
                    inst_scope,
                    p.pre_type,
                    pre_members
                );
                active_ast_inst_scope_ = prev_inst;
                if (last_record_deferred_)
                {
                    last_record_deferred_ = false;
                    scopes_.close(inst_scope);
                    remaining.push_back(std::move(p));
                }
                else
                {
                    progress = true;
                    if (!last_record_kept_inst_scope_)
                    {
                        scopes_.close(inst_scope);
                    }
                    last_record_kept_inst_scope_ = false;
                }
            }
            for (auto& r : remaining)
            {
                pending_class_completions_.push_back(std::move(r));
            }
        }
        // Phase 2: Re-compile deferred template class special members & methods
        // now that layouts are complete.
        auto bodies = std::move(deferred_class_bodies_);
        deferred_class_bodies_.clear();
        for (auto& d : bodies)
        {
            Tree tree(*graph_, d.file, opt_.max_region_nodes);
            auto entity = types_.get(d.type).entity;
            auto aroot = graph_->create_annotation();
            AnnotationContext ctx{aroot, tree.get(d.origin).span};
            ctx.nodes.emplace(d.origin, entity);
            for (auto& pn : d.parameter_names)
            {
                ctx.parameter_names.insert(pn);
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
            PackBindings deferred_packs(*this);
            bind_enclosing_packs(d.members, deferred_packs);
            auto* dr    = types_.record(d.type);
            for (auto& sp : d.specials)
            {
                auto sp_arity = std::uint32_t(
                    1 + (dr ? dr->bases.size() + dr->members.size() : 0)
                    + types_.get(sp.declaration.type).parameters.size()
                );
                try
                {
                    compile_special(tree, sp, d.type, d.members);
                }
                catch (Failure const&)
                {
                    functions_[sp.function] = {
                        std::max<std::uint32_t>(1, sp_arity),
                        sp_arity,
                        false,
                        {{.op = vm::Op::NonConstant}}
                    };
                }
            }
            if (auto it = record_methods_.find(entity);
                it != record_methods_.end())
            {
                for (auto mi : d.method_indices)
                {
                    if (mi < record_methods_[entity].size())
                    {
                        auto& mm      = record_methods_[entity][mi];
                        auto  m_fn    = mm.function;
                        auto& msig    = types_.get(mm.declaration.type);
                        bool  msret   = !types_.reference(msig.element)
                                        && types_.get(msig.element).kind
                                               == TypeKind::Record;
                        auto  m_arity = std::uint32_t(
                            1 + msig.parameters.size() + (msret ? 1u : 0u)
                        );
                        try
                        {
                            compile_method(tree, mm, d.type, d.members);
                        }
                        catch (Failure const&)
                        {
                            functions_[m_fn] = {
                                std::max<std::uint32_t>(1, m_arity),
                                m_arity,
                                false,
                                {{.op = vm::Op::NonConstant}}
                            };
                        }
                    }
                }
            }
            if (d.inst_scope)
            {
                scopes_.close(d.inst_scope);
            }
        }
    }

    TypeId Session::instantiate_ast_alias(
        SymbolId                         sym,
        std::vector<templates::Argument> args
    )
    {
        for (auto& a : args)
        {
            if (a.kind == templates::ArgKind::Type && dependent(types_, a.type))
            {
                fail(Error::Unsupported, "dependent template argument");
            }
        }
        auto&          tmpl = ast_alias_templates_.at(sym);
        Tree           tree(*graph_, tmpl.file, opt_.max_region_nodes);
        DiagFrameGuard diag_frame(
            *this,
            to_diag_span(tree, tmpl.origin),
            "in instantiation of alias template '" + scopes_.get(sym).name + "'"
        );
        auto aroot = graph_->create_annotation();
        raw_publish(aroot, InstanceOrigin, st::Value::node(tmpl.origin));
        AnnotationContext ctx{aroot, tree.get(tmpl.origin).span};
        for (auto& p : tmpl.params)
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

        auto inst_scope = scopes_.create(tmpl.file, tmpl.scope);
        scopes_.set_allow_late_decl(inst_scope, true);
        BoundTypes               bound(*this);
        PackBindings             pack_bindings(*this);
        TypeTemplateBindings     ttb(*this);
        VariableTemplateBindings vtb(*this);
        ConceptBindings          cb(*this);
        for (std::size_t i = 0; i < tmpl.params.size(); ++i)
        {
            auto& p = tmpl.params[i];
            if (p.pack)
            {
                auto rest = std::span<templates::Argument const>(args).subspan(
                    std::min(i, args.size())
                );
                auto dep  = (p.kind == templates::ArgKind::Type
                             || p.kind == templates::ArgKind::Template)
                                ? types_.nominal(TypeKind::Dependent, p.syntax)
                                : types_.builtin(Builtin::ULongLong);
                auto nk   = p.kind == templates::ArgKind::Type ? NameKind::Type
                            : p.kind == templates::ArgKind::Template
                                ? NameKind::Template
                                : NameKind::Variable;
                auto psym = scopes_.declare(
                    inst_scope,
                    {p.name, nk, dep, annotation_node(p.syntax), tmpl.file, 0}
                );
                pack_bindings.add(psym, rest);
                scope_packs_[inst_scope].emplace_back(
                    psym,
                    std::vector<templates::Argument>(rest.begin(), rest.end())
                );
                continue;
            }
            templates::Argument a{};
            if (i < args.size())
            {
                a = args[i];
            }
            else if (p.default_syntax)
            {
                a = (p.kind == templates::ArgKind::Type)
                        ? templates::Argument::type_arg(
                              type_id(tree, p.default_syntax, inst_scope)
                          )
                        : value_argument(tree, p.default_syntax, inst_scope);
            }
            else
            {
                scopes_.close(inst_scope);
                fail(Error::Type, "missing alias template argument");
            }
            bind_ast_template_arg(
                inst_scope,
                p,
                a,
                tmpl.file,
                bound,
                ttb,
                vtb,
                cb
            );
        }
        TypeId res = type_id(tree, tmpl.rhs_node, inst_scope);
        scopes_.close(inst_scope);
        return res;
    }

    TypeId Session::instantiate_type(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        NodeId   qualifier,
        SymbolId reflected
    )
    {
        auto sym = canonical_type_template(
            reflected ? reflected
                      : type_template_symbol(tree, n, scope, qualifier)
        );
        if (variable_templates_.contains(canonical_variable_template(sym)))
        {
            fail(Error::Type, "variable template is not a type template");
        }
        auto args = explicit_template_arguments(tree, n, scope);
        if (ast_class_templates_.contains(sym))
        {
            return instantiate_ast_class(sym, std::move(args));
        }
        if (ast_alias_templates_.contains(sym))
        {
            return instantiate_ast_alias(sym, std::move(args));
        }
        auto it = template_ids_.find(sym);
        if (it == template_ids_.end())
        {
            fail(Error::Unsupported, "template requires an instantiation plan");
        }
        if (function_templates_.contains(sym))
        {
            fail(Error::Type, "function template is not a type");
        }
        return instantiate_type_arguments(sym, std::move(args));
    }

    TypeId Session::instantiate_type_arguments(
        SymbolId                         sym,
        std::vector<templates::Argument> args
    )
    {
        sym = canonical_type_template(sym);
        if (sym && sym == native_initializer_list_template_ && args.size() == 1
            && args[0].kind == templates::ArgKind::Type)
        {
            auto key = std::pair{sym, args};
            if (auto it = ast_class_instances_.find(key);
                it != ast_class_instances_.end())
            {
                return it->second;
            }
            auto ent  = native_meta_node(scopes_.get(sym).syntax);
            auto rec  = types_.nominal(TypeKind::Record, ent);
            auto cptr = types_.pointer(types_.qualify(args[0].type, CV::Const));
            (void)types_.define_record(
                rec,
                false,
                {{"begin_", cptr, native_meta_node(ent), Access::Public},
                 {"end_", cptr, native_meta_node(ent), Access::Public}}
            );
            TypeId elem_t = args[0].type;
            ast_class_instances_.emplace(std::move(key), rec);
            record_specialization_info_.emplace(
                rec,
                SpecializationInfo{sym, std::move(args)}
            );
            native_initializer_list_elems_.emplace(rec, elem_t);
            return rec;
        }
        if (ast_class_templates_.contains(sym))
        {
            return instantiate_ast_class(sym, std::move(args));
        }
        if (ast_alias_templates_.contains(sym))
        {
            return instantiate_ast_alias(sym, std::move(args));
        }
        std::optional<SuppressPublish> probe_sp;
        if (probe_depth_ && !suppress_publish_depth_)
        {
            probe_sp.emplace(*this);
        }
        auto it = template_ids_.find(sym);
        if (it == template_ids_.end() || function_templates_.contains(sym))
        {
            fail(Error::Type, "expected type template");
        }
        auto                  entity          = it->second;
        RecordTemplate const* selected_record = nullptr;
        NodeId                origin          = scopes_.get(sym).syntax;
        RecordFamily*         family          = nullptr;
        std::vector<TypeId>   original_args;
        if (auto record = record_templates_.find(sym);
            record != record_templates_.end())
        {
            selected_record = &record->second;
            family          = &record_families_.at(sym);
            if (family->type_arity)
            {
                args = templates_.normalize_arguments(entity, 1, args);
                if (args.size() != family->type_arity)
                {
                    fail(
                        Error::Conflict,
                        "class template argument normalization"
                    );
                }
                std::vector<TypeId> todo;
                for (auto arg : args)
                {
                    if (arg.kind != templates::ArgKind::Type)
                    {
                        fail(Error::Conflict, "class template argument kind");
                    }
                    original_args.push_back(arg.type);
                    todo.push_back(arg.type);
                }
                std::set<TypeId> seen;
                while (!todo.empty())
                {
                    auto x = todo.back();
                    todo.pop_back();
                    if (!seen.insert(x).second)
                    {
                        continue;
                    }
                    if (seen.size() > opt_.max_region_nodes)
                    {
                        fail(Error::Budget, "class argument type budget");
                    }
                    auto& t = types_.get(x);
                    if (t.kind == TypeKind::Dependent)
                    {
                        fail(
                            Error::Unsupported,
                            "dependent class template application"
                        );
                    }
                    if (t.element)
                    {
                        todo.push_back(t.element);
                    }
                    todo.insert(
                        todo.end(),
                        t.parameters.begin(),
                        t.parameters.end()
                    );
                }
                auto [special, deduced] =
                    choose_record_specialization(*family, original_args);
                if (special)
                {
                    entity          = special->origin.slot;
                    origin          = special->origin;
                    selected_record = &special->plan;
                    args            = std::move(deduced);
                }
            }
        }
        auto saved_args = args;
        auto id         = templates_.request(
            {entity,
             1,
             template_environments_.at(sym),
             std::move(args),
             templates::Context::Required}
        );
        std::size_t fuel = opt_.max_template_steps;
        while (fuel)
        {
            auto result = templates_.inspect(id);
            if (result.state == templates::State::Complete)
            {
                if (selected_record)
                {
                    std::vector<templates::Argument> refl_args;
                    if (!original_args.empty())
                    {
                        for (auto t : original_args)
                        {
                            refl_args.push_back(
                                templates::Argument::type_arg(t)
                            );
                        }
                    }
                    else
                    {
                        refl_args = saved_args;
                    }
                    auto type = materialize_record_instance(
                        id,
                        *selected_record,
                        result.results,
                        origin,
                        sym,
                        std::move(refl_args)
                    );
                    if (!original_args.empty())
                    {
                        family->used.insert(original_args);
                    }
                    return type;
                }
                if (result.results.size() != 1
                    || result.results[0].kind != templates::ArgKind::Type)
                {
                    fail(Error::Type, "alias template result type");
                }
                return result.results[0].type;
            }
            if (result.state >= templates::State::Sfinae)
            {
                fail(result.error, "template instantiation failed");
            }
            auto n = templates_.pump(std::min<std::size_t>(fuel, 1024), stop_);
            if (!n)
            {
                fail(
                    Error::Missing,
                    "template instantiation awaits an external fact"
                );
            }
            fuel -= n;
        }
        fail(Error::Budget, "template instantiation fuel");
    }

    std::optional<SymbolId> Session::direct_pack_symbol(
        Tree&   tree,
        NodeId  n,
        ScopeId scope
    )
    {
        if (!n)
        {
            return {};
        }
        auto ts = tree.tokens(n, opt_.max_region_nodes);
        if (ts.size() != 1 || tree.get(ts[0]).token != Token::Identifier)
        {
            return {};
        }
        auto found = lookup(
            scope,
            tree.identifier(ts[0]),
            tree.get(ts[0]).span.range.begin
        );
        if (found.status != Status::Valid || found.symbols.size() != 1)
        {
            return {};
        }
        auto id = found.symbols.front();
        if (!active_packs_.contains(id) && !runtime_packs_.contains(id)
            && !global_packs_.contains(id))
        {
            return {};
        }
        return id;
    }

    Session::EvalExpr Session::pack_element(
        SymbolId    id,
        std::size_t i,
        Builder&    b
    )
    {
        if (i >= pack_size(id))
        {
            fail(Error::Substitution, "pack index out of bounds");
        }
        if (auto git = global_packs_.find(id); git != global_packs_.end())
        {
            return global_subobject_expr(b, git->second.elements[i], id);
        }
        if (auto it = runtime_packs_.find(id); it != runtime_packs_.end())
        {
            auto& p    = it->second;
            auto  type = p.types[i];
            if (p.builder == &b && i < p.objects.size()
                && p.objects[i] != vm::invalid && types_.record(type))
            {
                return object_expr(b, p.objects[i], type, Category::LValue);
            }
            if (!p.addresses.empty())
            {
                return {
                    {type, Category::LValue},
                    vm::invalid,
                    id,
                    p.builder == &b
                            && !contains(types_.get(type).cv, CV::Volatile)
                        ? p.addresses[i]
                        : vm::invalid
                };
            }
            return {
                {type, Category::LValue},
                p.builder == &b && !contains(types_.get(type).cv, CV::Volatile)
                    ? p.first + std::uint32_t(i)
                    : b.trap(),
                id
            };
        }
        auto a = active_packs_.at(id)[i];
        if (a.kind != templates::ArgKind::Value)
        {
            fail(Error::Type, "pack element does not denote a value");
        }
        if (types_.floating(a.type))
        {
            return {{a.type}, b.floating(a.float_value)};
        }
        return {{a.type}, b.integer(a.value)};
    }

    Session::EvalExpr Session::value_pack_index(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto [tok, index] = pack_index_parts(tree, n);
        auto id           = single_name(tree, tok, scope);
        if (!runtime_packs_.contains(id) && !active_packs_.contains(id)
            && !global_packs_.contains(id))
        {
            fail(Error::Type, "pack index requires a parameter pack");
        }
        auto i = constant_expression(tree, index, scope);
        if (i.negative() || i.bits >= pack_size(id))
        {
            fail(Error::Substitution, "pack index out of bounds");
        }
        return pack_element(id, std::size_t(i.bits), b);
    }

    TypeId Session::decltype_type(Tree& tree, NodeId n, ScopeId scope)
    {
        auto expr = tree.direct(n, "expression");
        if (!expr)
        {
            fail(Error::Unsupported, "decltype expression shape");
        }
        auto core = expr;
        for (std::size_t i = 0; i < opt_.depth; ++i)
        {
            auto k = tree.kids(core);
            if (k.size() != 1 || !transparent_expression(tree.get(core).symbol))
            {
                break;
            }
            core = k[0];
        }
        TypeId result;
        auto   kind = tree.get(core).symbol;
        if (kind == "id-expression" || kind == "unqualified-id"
            || (kind == "Token" && tree.get(core).token == Token::Identifier))
        {
            if (!tree.collect(core, "simple-template-id", opt_.max_region_nodes)
                     .empty()
                || !tree.collect(
                            core,
                            "pack-index-expression",
                            opt_.max_region_nodes
                )
                        .empty())
            {
                fail(Error::Unsupported, "dependent decltype id");
            }
            auto  id   = unique_syntax(tree, core, scope);
            auto& decl = scopes_.get(id);
            if (decl.kind != NameKind::Variable
                && decl.kind != NameKind::Enumerator
                && decl.kind != NameKind::Function)
            {
                fail(
                    Error::Type,
                    "decltype id does not name an entity with a type"
                );
            }
            if (data_members_.contains(id) || dependent(types_, decl.type))
            {
                fail(
                    Error::Unsupported,
                    "decltype requires complete member/dependent context"
                );
            }
            result = decl.type;
            publish(
                core,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
        }
        else
        {
            if (kind == "class-member-access-expression")
            {
                fail(
                    Error::Unsupported,
                    "unparenthesized member decltype requires declared member "
                    "type"
                );
            }
            Builder probe(opt_.lowering);
            probe.object_scopes.emplace_back();
            auto value = expression(tree, expr, scope, probe);
            if (dependent(types_, value.expr.type))
            {
                fail(Error::Unsupported, "dependent decltype expression");
            }
            result = value.expr.category == Category::PRValue
                         ? value.expr.type
                         : types_.ref(
                               value.expr.type,
                               value.expr.category == Category::LValue
                           );
        }
        publish_type(n, result);
        return result;
    }
}  // namespace light::sema
