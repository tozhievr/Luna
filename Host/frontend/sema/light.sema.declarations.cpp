// light::sema::Session - aliases, namespaces, records, methods, enums, modules.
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
import light.sema.bmi;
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

    std::vector<Session::AstTemplateParam> Session::parse_ast_template_params(
        Tree&  tree,
        NodeId head
    )
    {
        std::vector<AstTemplateParam> out;
        auto                          list =
            head ? tree.direct(head, "template-parameter-list") : NodeId{};
        if (!list)
        {
            return out;
        }
        for (auto p :
             tree.collect(list, "template-parameter", opt_.templates.arguments))
        {
            AstTemplateParam param{};
            param.syntax = p;
            if (auto tp = tree.direct(p, "type-parameter"))
            {
                param.kind            = templates::ArgKind::Type;
                param.type_constraint = tree.direct(tp, "type-constraint");
                auto k                = tree.tokens(tp, 4096);
                bool has_ellipsis     = false;
                for (auto tk : k)
                {
                    if (tree.get(tk).token == Token::Ellipsis)
                    {
                        has_ellipsis = true;
                        break;
                    }
                }
                param.pack = has_ellipsis;
                if (auto def = tree.direct(tp, "type-id"))
                {
                    param.default_syntax = def;
                }
                // Find parameter name identifier (before '=' if any)
                std::size_t eq_pos = k.size();
                for (std::size_t i = 0; i < k.size(); ++i)
                {
                    if (tree.get(k[i]).token == Token::Assign)
                    {
                        eq_pos = i;
                        break;
                    }
                }
                if (eq_pos >= 2
                    && tree.get(k[eq_pos - 1]).token == Token::Identifier)
                {
                    param.token = k[eq_pos - 1];
                    param.name  = tree.identifier(param.token);
                }
                else
                {
                    param.token = k.empty() ? p : k.front();
                    param.name  = "$anon" + std::to_string(out.size());
                }
            }
            else if (auto vp = tree.direct(p, "parameter-declaration"))
            {
                param.kind      = templates::ArgKind::Value;
                param.type_spec = tree.direct(vp, "decl-specifier-seq");
                auto dn         = tree.direct(vp, "declarator");
                auto ds = dn ? tree.tokens(dn, 4096) : std::vector<NodeId>{};
                for (auto tk : ds)
                {
                    if (tree.get(tk).token == Token::Ellipsis)
                    {
                        param.pack = true;
                        break;
                    }
                }
                if (!ds.empty()
                    && tree.get(ds.back()).token == Token::Identifier)
                {
                    param.token = ds.back();
                    param.name  = tree.identifier(param.token);
                }
                else
                {
                    param.token = vp;
                    param.name  = "$v" + std::to_string(out.size());
                }
                if (auto init = tree.direct(vp, "initializer-clause"))
                {
                    param.default_syntax = init;
                }
            }
            else if (
                auto tt = tree.direct(p, "type-tt-parameter")
                              ? tree.direct(p, "type-tt-parameter")
                          : tree.direct(p, "variable-tt-parameter")
                              ? tree.direct(p, "variable-tt-parameter")
                              : tree.direct(p, "concept-tt-parameter")
            )
            {
                param.kind           = templates::ArgKind::Template;
                auto        k        = tree.tokens(tt, 256);
                std::size_t scan_end = k.size(), head_end = 0;
                int         ang       = 0;
                bool        seen_head = false;
                for (std::size_t i = 0; i < k.size(); ++i)
                {
                    auto tk = tree.get(k[i]).token;
                    if (tk == Token::Less)
                    {
                        ++ang;
                        seen_head = true;
                    }
                    else if (
                        ang > 0
                        && (tk == Token::Greater || tk == Token::ShiftRight)
                    )
                    {
                        ang = std::max(
                            0,
                            ang - (tk == Token::ShiftRight ? 2 : 1)
                        );
                        if (ang == 0)
                        {
                            head_end = i + 1;
                        }
                    }
                    else if (seen_head && ang == 0 && tk == Token::Assign)
                    {
                        scan_end = i;
                        break;
                    }
                }
                for (std::size_t i = head_end; i < scan_end; ++i)
                {
                    if (tree.get(k[i]).token == Token::Ellipsis)
                    {
                        param.pack = true;
                        break;
                    }
                }
                for (std::size_t i = scan_end; i > head_end; --i)
                {
                    if (tree.get(k[i - 1]).token == Token::Identifier)
                    {
                        param.token = k[i - 1];
                        param.name  = tree.identifier(param.token);
                        break;
                    }
                }
                if (param.name.empty())
                {
                    param.token = tt;
                    param.name  = "$tt" + std::to_string(out.size());
                }
            }
            else
            {
                fail(Error::Unsupported, "unsupported AST template parameter");
            }
            out.push_back(std::move(param));
        }
        return out;
    }

    void Session::register_ast_template(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    explicit_specialization
    )
    {
        auto head         = tree.direct(n, "template-head"),
             declaration  = tree.direct(n, "declaration"),
             concept_decl = tree.direct(n, "concept-definition");
        if (concept_decl)
        {
            declaration = concept_decl;
        }
        if ((!head && !explicit_specialization) || !declaration)
        {
            fail(Error::Conflict, "missing template head or declaration");
        }
        auto alias  = unwrap_decl(tree, declaration);
        auto file   = tree.get(n).span.file;
        auto params = parse_ast_template_params(tree, head);
        {
            bool is_fn_t = (tree.get(alias).symbol == "function-definition");
            if (!is_fn_t && tree.get(alias).symbol == "simple-declaration")
            {
                if (auto il = tree.direct(alias, "init-declarator-list"))
                {
                    auto items = tree.collect(
                        il,
                        "init-declarator",
                        opt_.max_region_nodes
                    );
                    if (items.size() == 1
                        && !tree.direct(items[0], "initializer")
                        && !tree.collect(
                                    items[0],
                                    "parameters-and-qualifiers",
                                    opt_.max_region_nodes
                        )
                                .empty())
                    {
                        is_fn_t = true;
                    }
                }
            }
            bool is_cls_t = false;
            if (!is_fn_t && tree.get(alias).symbol == "simple-declaration")
            {
                if (auto st = tree.direct(alias, "standalone-type-declaration"))
                {
                    if (tree.direct(st, "class-specifier")
                        || tree.direct(st, "elaborated-type-specifier"))
                    {
                        is_cls_t = true;
                    }
                }
            }
            if (!is_fn_t && !is_cls_t && !explicit_specialization)
            {
                bool seen_def = false;
                for (auto& tp : params)
                {
                    if (tp.default_syntax)
                    {
                        seen_def = true;
                    }
                    else if (seen_def && !tp.pack)
                    {
                        fail(
                            Error::Type,
                            "template parameter missing default argument"
                        );
                    }
                }
            }
        }
        {
            std::set<std::string> pack_names;
            for (auto& tp : params)
            {
                if (tp.pack && !tp.name.empty() && !tp.name.starts_with("$"))
                {
                    pack_names.insert(tp.name);
                }
            }
            if (!pack_names.empty())
            {
                std::function<bool(NodeId, bool)> find_unexpanded =
                    [&](NodeId cur, bool has_ell) -> bool
                {
                    if (!cur)
                    {
                        return false;
                    }
                    auto& cn = tree.get(cur);
                    if (cn.leaf())
                    {
                        return !has_ell && cn.token == Token::Identifier
                               && pack_names.contains(tree.identifier(cur));
                    }
                    auto sym = cn.symbol;
                    if (sym == "fold-expression"
                        || sym == "pack-index-specifier"
                        || sym == "pack-index-expression"
                        || sym == "pack-index-template-name")
                    {
                        return false;
                    }
                    if (sym == "unary-expression")
                    {
                        auto ts = tree.tokens(cur, opt_.max_region_nodes);
                        if (ts.size() >= 2 && tree.spelling(ts[0]) == "sizeof"
                            && tree.get(ts[1]).token == Token::Ellipsis)
                        {
                            return false;
                        }
                    }
                    bool local_ell = has_ell;
                    if (sym == "template-argument-list"
                        || sym == "initializer-list"
                        || sym == "parameter-declaration-clause"
                        || sym == "base-specifier-list"
                        || sym == "mem-initializer-list"
                        || sym == "capture-list")
                    {
                        auto ks = tree.kids(cur);
                        for (std::size_t ki = 0; ki < ks.size(); ++ki)
                        {
                            bool next_ell =
                                (ki + 1 < ks.size()
                                 && tree.get(ks[ki + 1]).leaf()
                                 && tree.get(ks[ki + 1]).token
                                        == Token::Ellipsis);
                            if (!next_ell)
                            {
                                auto kts =
                                    tree.tokens(ks[ki], opt_.max_region_nodes);
                                for (auto tk : kts)
                                {
                                    if (tree.get(tk).token == Token::Ellipsis)
                                    {
                                        next_ell = true;
                                        break;
                                    }
                                }
                            }
                            if (find_unexpanded(ks[ki], has_ell || next_ell))
                            {
                                return true;
                            }
                        }
                        return false;
                    }
                    if (sym == "alias-declaration" || sym == "defining-type-id"
                        || sym == "type-id")
                    {
                        for (auto tk : tree.tokens(cur, opt_.max_region_nodes))
                        {
                            if (tree.get(tk).token == Token::Ellipsis)
                            {
                                local_ell = true;
                                break;
                            }
                        }
                    }
                    for (auto ch : tree.kids(cur))
                    {
                        if (find_unexpanded(ch, local_ell))
                        {
                            return true;
                        }
                    }
                    return false;
                };
                if (tree.get(alias).symbol == "alias-declaration")
                {
                    if (auto rhs = tree.direct(alias, "defining-type-id"))
                    {
                        if (find_unexpanded(rhs, false))
                        {
                            fail(Error::Type, "unexpanded parameter pack");
                        }
                    }
                }
                else if (tree.get(alias).symbol == "simple-declaration")
                {
                    if (auto st =
                            tree.direct(alias, "standalone-type-declaration"))
                    {
                        if (auto rec = tree.direct(st, "class-specifier"))
                        {
                            for (auto ad : tree.collect(
                                     rec,
                                     "alias-declaration",
                                     opt_.max_region_nodes
                                 ))
                            {
                                if (auto rhs =
                                        tree.direct(ad, "defining-type-id"))
                                {
                                    if (find_unexpanded(rhs, false))
                                    {
                                        fail(
                                            Error::Type,
                                            "unexpanded parameter pack"
                                        );
                                    }
                                }
                            }
                            for (auto md : tree.collect(
                                     rec,
                                     "member-declaration",
                                     opt_.max_region_nodes
                                 ))
                            {
                                if (tree.direct(md, "template-declaration"))
                                {
                                    continue;
                                }
                                bool has_ell = false;
                                for (auto tk :
                                     tree.tokens(md, opt_.max_region_nodes))
                                {
                                    if (tree.get(tk).token == Token::Ellipsis)
                                    {
                                        has_ell = true;
                                        break;
                                    }
                                }
                                if (!has_ell && find_unexpanded(md, false))
                                {
                                    fail(
                                        Error::Type,
                                        "unexpanded parameter pack"
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }

        NodeId record{};
        NodeId fwd_elab{};
        if (tree.get(alias).symbol == "simple-declaration")
        {
            if (auto standalone =
                    tree.direct(alias, "standalone-type-declaration"))
            {
                record = tree.direct(standalone, "class-specifier");
                if (!record)
                {
                    fwd_elab =
                        tree.direct(standalone, "elaborated-type-specifier");
                }
            }
        }
        if (record || fwd_elab)
        {
            // AST-backed templates (including traits with aliases or static
            // members) instantiate the class-specifier without its wrapper.
            if (record)
            {
                auto seq = tree.direct(alias, "attribute-specifier-seq");
                auto attrs = attributes(tree, seq, AttrPosition::Standalone, scope);
                attrs.strict = files_.at(tree.get(n).span.file).active_consteval;
                type_attributes_[record] = attrs;
            }
            NodeId name_container = record
                                        ? tree.direct(
                                              tree.direct(record, "class-head"),
                                              "class-head-name"
                                          )
                                        : fwd_elab;
            if (!name_container)
            {
                fail(Error::Type, "AST class template missing name");
            }
            if (auto id = tree.direct(name_container, "simple-template-id"))
            {
                auto tname = tree.direct(id, "template-name");
                if (!tname)
                {
                    fail(
                        Error::Type,
                        "AST class specialization missing template name"
                    );
                }
                auto tok     = tree.simple_identifier(tname);
                auto primary = single_name(tree, tok, scope);
                auto it      = ast_class_templates_.find(primary);
                if (it == ast_class_templates_.end())
                {
                    if (record_templates_.contains(primary))
                    {
                        NodeId p_origin = scopes_.get(primary).syntax;
                        FileId p_file   = graph_->info(p_origin).file;
                        Tree   p_tree(*graph_, p_file, opt_.max_region_nodes);
                        auto p_head = p_tree.direct(p_origin, "template-head");
                        auto p_decl = unwrap_decl(
                            p_tree,
                            p_tree.direct(p_origin, "declaration")
                        );
                        auto p_st = p_tree.direct(
                            p_decl,
                            "standalone-type-declaration"
                        );
                        auto p_rec =
                            p_st ? p_tree.direct(p_st, "class-specifier")
                                 : NodeId{};
                        auto p_params =
                            parse_ast_template_params(p_tree, p_head);
                        it = ast_class_templates_
                                 .emplace(
                                     primary,
                                     AstClassTemplate{
                                         p_origin,
                                         p_rec,
                                         scopes_.get(primary).declaring_scope,
                                         p_file,
                                         std::move(p_params),
                                         {}
                                     }
                                 )
                                 .first;
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "specialization primary is not an AST class "
                            "template"
                        );
                    }
                }
                NodeId req =
                    head ? tree.direct(head, "requires-clause") : NodeId{};
                if (!explicit_specialization)
                {
                    auto arg_list = tree.direct(id, "template-argument-list");
                    auto items    = arg_list
                                        ? argument_items(
                                              tree,
                                              arg_list,
                                              "template-argument-list",
                                              "template-argument"
                                          )
                                        : std::vector<std::pair<NodeId, bool>>{};
                    if (items.size() == it->second.params.size())
                    {
                        bool all_ident = true;
                        for (std::size_t pi = 0; pi < items.size(); ++pi)
                        {
                            auto ts = tree.tokens(
                                items[pi].first,
                                opt_.max_region_nodes
                            );
                            if (items[pi].second != it->second.params[pi].pack
                                || ts.size() != 1
                                || tree.get(ts[0]).token != Token::Identifier
                                || pi >= params.size()
                                || tree.identifier(ts[0]) != params[pi].name)
                            {
                                all_ident = false;
                                break;
                            }
                        }
                        if (all_ident && !req
                            && !std::ranges::any_of(
                                params,
                                [](AstTemplateParam const& p)
                                {
                                    return bool(p.type_constraint);
                                }
                            ))
                        {
                            fail(
                                Error::Type,
                                "partial specialization does not specialize "
                                "any template arguments"
                            );
                        }
                    }
                }
                it->second.specs.push_back(
                    {n,
                     record,
                     tree.direct(id, "template-argument-list"),
                     scope,
                     file,
                     std::move(params),
                     explicit_specialization,
                     req}
                );
                return;
            }
            if (explicit_specialization)
            {
                fail(
                    Error::Type,
                    "explicit class specialization requires template-id"
                );
            }
            NodeId tok{};
            if (record)
            {
                tok = tree.simple_identifier(name_container);
            }
            else
            {
                auto ts = tree.tokens(fwd_elab, 16);
                if (ts.size() < 2
                    || tree.get(ts.back()).token != Token::Identifier)
                {
                    fail(
                        Error::Type,
                        "class template forward declaration name"
                    );
                }
                tok = ts.back();
            }
            auto     cname    = tree.identifier(tok);
            auto     existing = scopes_.existing(scope, cname);
            SymbolId sym{};
            if (!existing.empty()
                && ast_class_templates_.contains(existing.front()))
            {
                sym         = existing.front();
                auto& prior = ast_class_templates_[sym];
                for (std::size_t pi = 0;
                     pi < std::min(prior.params.size(), params.size());
                     ++pi)
                {
                    if (prior.params[pi].default_syntax
                        && params[pi].default_syntax)
                    {
                        fail(
                            Error::Type,
                            "duplicate default template argument"
                        );
                    }
                }
                if (record && !prior.record_node)
                {
                    prior.origin      = n;
                    prior.record_node = record;
                    for (std::size_t pi = 0;
                         pi < params.size() && pi < prior.params.size();
                         ++pi)
                    {
                        if (!params[pi].default_syntax
                            && prior.params[pi].default_syntax)
                        {
                            params[pi].default_syntax =
                                prior.params[pi].default_syntax;
                        }
                    }
                    prior.params = std::move(params);
                    prior.scope  = scope;
                    prior.file   = file;
                }
                else
                {
                    bool added_default = false;
                    for (std::size_t pi = 0;
                         pi < params.size() && pi < prior.params.size();
                         ++pi)
                    {
                        if (!prior.params[pi].default_syntax
                            && params[pi].default_syntax)
                        {
                            prior.params[pi].default_syntax =
                                params[pi].default_syntax;
                            added_default = true;
                        }
                    }
                    if (!prior.record_node && added_default)
                    {
                        for (std::size_t pi = 0;
                             pi < params.size() && pi < prior.params.size();
                             ++pi)
                        {
                            if (!params[pi].name.empty()
                                && !params[pi].name.starts_with("$"))
                            {
                                prior.params[pi].name  = params[pi].name;
                                prior.params[pi].token = params[pi].token;
                            }
                        }
                        prior.scope = scope;
                        prior.file  = file;
                    }
                }
                {
                    bool seen_def = false;
                    for (auto& tp : prior.params)
                    {
                        if (tp.default_syntax)
                        {
                            seen_def = true;
                        }
                        else if (seen_def && !tp.pack)
                        {
                            fail(
                                Error::Type,
                                "template parameter missing default argument"
                            );
                        }
                    }
                }
            }
            else
            {
                {
                    bool seen_def = false;
                    for (auto& tp : params)
                    {
                        if (tp.default_syntax)
                        {
                            seen_def = true;
                        }
                        else if (seen_def && !tp.pack)
                        {
                            fail(
                                Error::Type,
                                "template parameter missing default argument"
                            );
                        }
                    }
                }
                Declaration d{
                    cname,
                    NameKind::Template,
                    types_.nominal(TypeKind::Dependent, n),
                    n,
                    file,
                    std::max(
                        tree.get(tok).span.range.end(),
                        scopes_.watermark_of(scope)
                    )
                };
                sym = scopes_.declare(scope, std::move(d));
                ast_class_templates_.emplace(
                    sym,
                    AstClassTemplate{
                        n,
                        record,
                        scope,
                        file,
                        std::move(params),
                        {}
                    }
                );
                register_template_entity(sym, alloc_template_entity(n.slot));
                template_environments_.try_emplace(sym, scope.slot);
            }
            return;
        }
        if (tree.get(alias).symbol == "alias-declaration")
        {
            auto rhs = tree.direct(alias, "defining-type-id");
            auto k   = tree.kids(alias);
            if (!rhs || k.size() < 4
                || tree.get(k[1]).token != Token::Identifier)
            {
                fail(Error::Unsupported, "AST alias template shape");
            }
            auto        tok = k[1];
            Declaration d{
                tree.identifier(tok),
                NameKind::Template,
                types_.nominal(TypeKind::Dependent, n),
                n,
                file,
                std::max(
                    tree.get(n).span.range.end(),
                    scopes_.watermark_of(scope)
                )
            };
            auto sym = scopes_.declare(scope, std::move(d));
            ast_alias_templates_.emplace(
                sym,
                AstAliasTemplate{n, rhs, scope, file, std::move(params)}
            );
            register_template_entity(sym, alloc_template_entity(n.slot));
            template_environments_.try_emplace(sym, scope.slot);
            return;
        }
        if (tree.get(alias).symbol == "function-definition")
        {
            auto dn   = tree.direct(alias, "declarator"),
                 body = tree.direct(alias, "function-body");
            auto names =
                dn ? tree.collect(dn, "declarator-id", opt_.max_region_nodes)
                   : std::vector<NodeId>{};
            if (names.empty())
            {
                fail(Error::Type, "AST function template missing name");
            }
            {
                auto        qts     = tree.tokens(names.front(), 64);
                std::size_t last_sr = qts.size();
                for (std::size_t qi = 0; qi < qts.size(); ++qi)
                {
                    if (tree.get(qts[qi]).token == Token::ScopeResolution)
                    {
                        last_sr = qi;
                    }
                }
                if (last_sr < qts.size())
                {
                    auto sr_begin = tree.get(qts[last_sr]).span.range.begin;
                    auto tids     = tree.collect(
                        names.front(),
                        "simple-template-id",
                        opt_.max_region_nodes
                    );
                    NodeId outer_tid{};
                    for (auto tid : tids)
                    {
                        auto r = tree.get(tid).span.range;
                        if (r.end() <= sr_begin
                            && (!outer_tid
                                || r.end()
                                       > tree.get(outer_tid).span.range.end()
                                || (r.end()
                                        == tree.get(outer_tid).span.range.end()
                                    && r.length > tree.get(outer_tid)
                                                      .span.range.length)))
                        {
                            outer_tid = tid;
                        }
                    }
                    if (outer_tid)
                    {
                        auto tid_begin   = tree.get(outer_tid).span.range.begin;
                        bool leading_abs = false;
                        std::vector<std::string> qns;
                        bool                     qok = true;
                        for (std::size_t qi = 0; qi < qts.size(); ++qi)
                        {
                            auto qr = tree.get(qts[qi]).span.range;
                            if (qr.end() > tid_begin)
                            {
                                break;
                            }
                            auto tk = tree.get(qts[qi]).token;
                            if (tk == Token::ScopeResolution)
                            {
                                if (qi == 0)
                                {
                                    leading_abs = true;
                                }
                            }
                            else if (tk == Token::Identifier)
                            {
                                qns.push_back(tree.identifier(qts[qi]));
                            }
                            else
                            {
                                qok = false;
                                break;
                            }
                        }
                        if (qok)
                        {
                            if (auto tname =
                                    tree.direct(outer_tid, "template-name"))
                            {
                                qns.push_back(tree.identifier(
                                    tree.simple_identifier(tname)
                                ));
                                auto qr = qualified_lookup(
                                    scope,
                                    qns,
                                    tree.get(outer_tid).span.range.begin,
                                    leading_abs
                                );
                                if (qr.status == Status::Valid
                                    && qr.symbols.size() == 1)
                                {
                                    auto csym = canonical_type_template(
                                        qr.symbols.front()
                                    );
                                    if (ast_class_templates_.contains(csym))
                                    {
                                        ast_class_templates_.at(csym)
                                            .out_of_line_members.push_back(
                                                AstOutOfLineMember{
                                                    n,
                                                    alias,
                                                    scope,
                                                    file,
                                                    std::move(params)
                                                }
                                            );
                                        return;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            std::string fname;
            if (auto ops =
                    tree.collect(names.front(), "operator-function-id", 2);
                !ops.empty())
            {
                auto ots = tree.tokens(ops.front(), 8);
                fname    = "operator";
                for (std::size_t oi = 1; oi < ots.size(); ++oi)
                {
                    fname += tree.spelling(ots[oi]);
                }
            }
            else if (
                auto convs =
                    tree.collect(names.front(), "conversion-function-id", 2);
                !convs.empty()
            )
            {
                fname = "$conv_" + std::to_string(n.slot);
            }
            else
            {
                auto tok = tree.simple_identifier(names.front());
                fname    = tree.identifier(tok);
            }
            if (auto fsp = tree.direct(alias, "decl-specifier-seq"))
            {
                bool is_friend_fn = std::ranges::any_of(
                    tree.tokens(fsp, 64),
                    [&](NodeId tk)
                    {
                        return tree.get(tk).token == Token::KwFriend;
                    }
                );
                if (is_friend_fn)
                {
                    ScopeId encl = scope;
                    while (encl && !namespace_scopes_.contains(encl)
                           && scopes_.parent(encl))
                    {
                        encl = scopes_.parent(encl);
                    }
                    if (auto owner_it =
                            active_record_member_scopes_.find(scope);
                        owner_it != active_record_member_scopes_.end())
                    {
                        record_friend_functions_[owner_it->second].insert(
                            {encl, fname}
                        );
                    }
                    ScopeId decl_scope =
                        (encl && encl != scope && !scopes_.is_closed(encl)
                         && scopes_.file_of(encl) == file)
                            ? encl
                            : scope;
                    Declaration fd{
                        fname,
                        NameKind::Template,
                        types_.nominal(TypeKind::Dependent, n),
                        n,
                        file,
                        std::max(
                            tree.get(n).span.range.end(),
                            scopes_.watermark_of(decl_scope)
                        )
                    };
                    fd.function_template = true;
                    auto fsym = scopes_.declare(decl_scope, std::move(fd));
                    if (files_.at(file).active_consteval) immediate_functions_.insert(fsym);
                    ast_function_templates_.emplace(
                        fsym,
                        AstFunctionTemplate{
                            n,
                            alias,
                            body,
                            head ? tree.direct(head, "requires-clause")
                                 : NodeId{},
                            tree.direct(alias, "requires-clause"),
                            decl_scope,
                            file,
                            std::move(params)
                        }
                    );
                    register_template_entity(
                        fsym,
                        alloc_template_entity(n.slot)
                    );
                    template_environments_.try_emplace(fsym, decl_scope.slot);
                    return;
                }
            }
            // If this is a templated constructor inside a class (conflicts with
            // injected class name), record as ctor template
            auto existing_same = scopes_.existing(scope, fname);
            if (!existing_same.empty()
                && scopes_.get(existing_same.front()).kind == NameKind::Type)
            {
                ast_ctor_templates_[scope].push_back(
                    AstFunctionTemplate{
                        n,
                        alias,
                        body,
                        head ? tree.direct(head, "requires-clause") : NodeId{},
                        tree.direct(alias, "requires-clause"),
                        scope,
                        file,
                        std::move(params)
                    }
                );
                return;
            }
            Declaration d{
                fname,
                NameKind::Template,
                types_.nominal(TypeKind::Dependent, n),
                n,
                file,
                std::max(
                    tree.get(n).span.range.end(),
                    scopes_.watermark_of(scope)
                )
            };
            d.function_template = true;
            auto sym            = scopes_.declare(scope, std::move(d));
            if (files_.at(file).active_consteval) immediate_functions_.insert(sym);
            ast_function_templates_.emplace(
                sym,
                AstFunctionTemplate{
                    n,
                    alias,
                    body,
                    head ? tree.direct(head, "requires-clause") : NodeId{},
                    tree.direct(alias, "requires-clause"),
                    scope,
                    file,
                    std::move(params)
                }
            );
            register_template_entity(sym, alloc_template_entity(n.slot));
            template_environments_.try_emplace(sym, scope.slot);
            return;
        }
        if (tree.get(alias).symbol == "simple-declaration")
        {
            auto list  = tree.direct(alias, "init-declarator-list");
            auto items = list ? tree.collect(
                                    list,
                                    "init-declarator",
                                    opt_.max_region_nodes
                                )
                              : std::vector<NodeId>{};
            if (items.size() == 1)
            {
                auto dn    = tree.direct(items[0], "declarator"),
                     init  = tree.direct(items[0], "initializer");
                auto names = dn ? tree.collect(
                                      dn,
                                      "declarator-id",
                                      opt_.max_region_nodes
                                  )
                                : std::vector<NodeId>{};
                if (!names.empty())
                {
                    std::string sname;
                    if (auto ops = tree.collect(
                            names.front(),
                            "operator-function-id",
                            2
                        );
                        !ops.empty())
                    {
                        auto ots = tree.tokens(ops.front(), 8);
                        sname    = "operator";
                        for (std::size_t oi = 1; oi < ots.size(); ++oi)
                        {
                            sname += tree.spelling(ots[oi]);
                        }
                    }
                    else if (
                        auto convs = tree.collect(
                            names.front(),
                            "conversion-function-id",
                            2
                        );
                        !convs.empty()
                    )
                    {
                        sname = "$conv_" + std::to_string(n.slot);
                    }
                    else if (
                        init
                        && !tree.collect(
                                    names.front(),
                                    "simple-template-id",
                                    opt_.max_region_nodes
                        )
                                .empty()
                    )
                    {
                        auto sids = tree.collect(
                            names.front(),
                            "simple-template-id",
                            opt_.max_region_nodes
                        );
                        NodeId sid = sids.front();
                        for (auto c : sids)
                        {
                            if (tree.get(c).span.range.length
                                > tree.get(sid).span.range.length)
                            {
                                sid = c;
                            }
                        }
                        auto sts = tree.tokens(sid, 64);
                        if (sts.empty()
                            || tree.get(sts[0]).token != Token::Identifier)
                        {
                            fail(
                                Error::Type,
                                "variable template specialization missing "
                                "identifier"
                            );
                        }
                        auto spname = tree.identifier(sts[0]);
                        auto found  = lookup(
                            scope,
                            spname,
                            tree.get(sts[0]).span.range.begin
                        );
                        SymbolId primary{};
                        if (found.status == Status::Valid)
                        {
                            for (auto s : found.symbols)
                            {
                                auto cs = canonical_variable_template(s);
                                if (variable_templates_.contains(cs))
                                {
                                    primary = cs;
                                    break;
                                }
                            }
                        }
                        if (!primary)
                        {
                            fail(
                                Error::Type,
                                "variable template specialization without "
                                "prior template declaration"
                            );
                        }
                        auto sp = tree.direct(alias, "decl-specifier-seq");
                        bool is_cexpr = false;
                        if (sp)
                        {
                            for (auto t : tree.tokens(sp, 32))
                            {
                                if (tree.get(t).token == Token::KwConstexpr)
                                {
                                    is_cexpr = true;
                                    break;
                                }
                            }
                        }
                        auto val_init =
                            initializer_expression(tree, init, false);
                        AstClassSpec m{
                            n,
                            NodeId{},
                            tree.direct(sid, "template-argument-list"),
                            scope,
                            file,
                            std::move(params),
                            explicit_specialization,
                            head ? tree.direct(head, "requires-clause")
                                 : NodeId{}
                        };
                        variable_templates_.at(primary).specs.push_back(
                            {std::move(m),
                             sp,
                             init,
                             val_init.expression ? val_init.expression : init,
                             is_cexpr}
                        );
                        return;
                    }
                    else
                    {
                        auto tok = tree.simple_identifier(names.front());
                        sname    = tree.identifier(tok);
                    }
                    if (!init
                        && !tree.collect(
                                    dn,
                                    "parameters-and-qualifiers",
                                    opt_.max_region_nodes
                        )
                                .empty())
                    {
                        if (auto fsp = tree.direct(alias, "decl-specifier-seq"))
                        {
                            bool is_friend_fn = std::ranges::any_of(
                                tree.tokens(fsp, 64),
                                [&](NodeId tk)
                                {
                                    return tree.get(tk).token
                                           == Token::KwFriend;
                                }
                            );
                            if (is_friend_fn)
                            {
                                if (auto owner_it = active_record_member_scopes_
                                                        .find(scope);
                                    owner_it
                                    != active_record_member_scopes_.end())
                                {
                                    ScopeId encl = scope;
                                    while (encl
                                           && !namespace_scopes_.contains(encl)
                                           && scopes_.parent(encl))
                                    {
                                        encl = scopes_.parent(encl);
                                    }
                                    record_friend_functions_[owner_it->second]
                                        .insert({encl, sname});
                                }
                                return;
                            }
                        }
                        // Function template prototype without body (e.g.
                        // `template<class T> add_rvalue_reference_t<T>
                        // declval() noexcept;`)
                        Declaration d{
                            sname,
                            NameKind::Template,
                            types_.nominal(TypeKind::Dependent, n),
                            n,
                            file,
                            std::max(
                                tree.get(n).span.range.end(),
                                scopes_.watermark_of(scope)
                            )
                        };
                        d.function_template = true;
                        auto sym = scopes_.declare(scope, std::move(d));
                        if (files_.at(file).active_consteval) immediate_functions_.insert(sym);
                        ast_function_templates_.emplace(
                            sym,
                            AstFunctionTemplate{
                                n,
                                alias,
                                NodeId{},
                                head ? tree.direct(head, "requires-clause")
                                     : NodeId{},
                                NodeId{},
                                scope,
                                file,
                                std::move(params)
                            }
                        );
                        register_template_entity(
                            sym,
                            alloc_template_entity(n.slot)
                        );
                        template_environments_.try_emplace(sym, scope.slot);
                        if (is_std_meta_intrinsic_scope(file, scope)
                            || (files_.contains(file)
                                && files_.at(file).module.name == "std"))
                        {
                            if (sname == "extract")
                            {
                                native_meta_template_specials_.emplace(
                                    sym,
                                    NativeMetaSpecial::Extract
                                );
                            }
                            else if (sname == "reflect_constant")
                            {
                                native_meta_template_specials_.emplace(
                                    sym,
                                    NativeMetaSpecial::ReflectConstant
                                );
                            }
                            else if (sname == "define_static_array")
                            {
                                native_meta_template_specials_.emplace(
                                    sym,
                                    NativeMetaSpecial::DefineStaticArray
                                );
                            }
                            else if (sname == "define_static_object")
                            {
                                native_meta_template_specials_.emplace(
                                    sym,
                                    NativeMetaSpecial::DefineStaticObject
                                );
                            }
                            else if (sname == "define_static_string")
                            {
                                native_meta_template_specials_.emplace(
                                    sym,
                                    NativeMetaSpecial::DefineStaticString
                                );
                            }
                        }
                        return;
                    }
                    if (init)
                    {
                        if (auto sids = tree.collect(
                                names.front(),
                                "simple-template-id",
                                opt_.max_region_nodes
                            );
                            !sids.empty())
                        {
                            NodeId sid = sids.front();
                            for (auto c : sids)
                            {
                                if (tree.get(c).span.range.length
                                    > tree.get(sid).span.range.length)
                                {
                                    sid = c;
                                }
                            }
                            auto sts = tree.tokens(sid, 64);
                            if (!sts.empty()
                                && tree.get(sts[0]).token == Token::Identifier)
                            {
                                auto spname = tree.identifier(sts[0]);
                                auto found  = lookup(
                                    scope,
                                    spname,
                                    tree.get(sts[0]).span.range.begin
                                );
                                SymbolId primary{};
                                if (found.status == Status::Valid)
                                {
                                    for (auto s : found.symbols)
                                    {
                                        auto cs =
                                            canonical_variable_template(s);
                                        if (variable_templates_.contains(cs))
                                        {
                                            primary = cs;
                                            break;
                                        }
                                    }
                                }
                                if (!primary)
                                {
                                    fail(
                                        Error::Type,
                                        "variable template specialization "
                                        "without prior template declaration"
                                    );
                                }
                                auto sp =
                                    tree.direct(alias, "decl-specifier-seq");
                                bool is_cexpr = false;
                                if (sp)
                                {
                                    for (auto t : tree.tokens(sp, 32))
                                    {
                                        if (tree.get(t).token
                                            == Token::KwConstexpr)
                                        {
                                            is_cexpr = true;
                                            break;
                                        }
                                    }
                                }
                                auto val_init =
                                    initializer_expression(tree, init, false);
                                AstClassSpec m{
                                    n,
                                    NodeId{},
                                    tree.direct(sid, "template-argument-list"),
                                    scope,
                                    file,
                                    std::move(params),
                                    explicit_specialization,
                                    head ? tree.direct(head, "requires-clause")
                                         : NodeId{}
                                };
                                variable_templates_.at(primary).specs.push_back(
                                    {std::move(m),
                                     sp,
                                     init,
                                     val_init.expression ? val_init.expression
                                                         : init,
                                     is_cexpr}
                                );
                                return;
                            }
                        }
                        auto tok = tree.simple_identifier(names.front());
                        // Variable template (arithmetic or record/dependent,
                        // e.g. `is_same_v`, `kAnchor<T>{}`, `kFieldName<T, I>`)
                        auto sp = tree.direct(alias, "decl-specifier-seq");
                        bool is_cexpr = false;
                        if (sp)
                        {
                            for (auto t :
                                 tree.tokens(sp, opt_.max_region_nodes))
                            {
                                if (tree.get(t).token == Token::KwConstexpr)
                                {
                                    is_cexpr = true;
                                    break;
                                }
                            }
                        }
                        TypeId vtype{};
                        bool   ast_var = true;
                        try
                        {
                            auto spec = specifiers(tree, sp, scope);
                            if (spec.type)
                            {
                                vtype = types_.qualify(spec.type, CV::Const);
                                if (types_.arithmetic(spec.type) && is_cexpr)
                                {
                                    ast_var = false;
                                }
                            }
                        }
                        catch (...)
                        {}
                        auto val_init =
                            initializer_expression(tree, init, ast_var);
                        if (!vtype)
                        {
                            vtype = types_.nominal(
                                TypeKind::Dependent,
                                sp ? sp : n
                            );
                        }
                        std::vector<TemplateParameterSource> ps;
                        for (auto& ap : params)
                        {
                            TypeId pvt{};
                            if (ap.kind == templates::ArgKind::Value
                                && ap.type_spec)
                            {
                                try
                                {
                                    auto psp =
                                        specifiers(tree, ap.type_spec, scope);
                                    if (psp.type)
                                    {
                                        pvt = psp.type;
                                    }
                                }
                                catch (...)
                                {}
                            }
                            if (ap.kind == templates::ArgKind::Value && !pvt)
                            {
                                pvt = size_type();
                            }
                            templates::Parameter tp{ap.kind, {}, ap.pack, pvt};
                            tp.default_value = std::nullopt;
                            ps.push_back(
                                {ap.token,
                                 ap.syntax,
                                 tp,
                                 {},
                                 false,
                                 false,
                                 ap.default_syntax}
                            );
                        }
                        auto sym = scopes_.declare(
                            scope,
                            {tree.identifier(tok),
                             NameKind::Template,
                             vtype,
                             n,
                             file,
                             std::max(
                                 tree.get(n).span.range.end(),
                                 scopes_.watermark_of(scope)
                             )}
                        );
                        variable_templates_.emplace(
                            sym,
                            VariableTemplate{
                                n,
                                val_init.expression ? val_init.expression
                                                    : init,
                                scope,
                                vtype,
                                std::move(ps),
                                sp,
                                init,
                                ast_var,
                                is_cexpr
                            }
                        );
                        variable_template_entities_.try_emplace(n.slot, sym);
                        publish_type(n, vtype);
                        return;
                    }
                }
            }
        }
        if (tree.get(alias).symbol == "deduction-guide")
        {
            if (explicit_specialization)
            {
                fail(
                    Error::Type,
                    "deduction guide cannot be explicit specialization"
                );
            }
            auto name_node = tree.direct(alias, "simple-template-name"),
                 result    = tree.direct(alias, "simple-template-id");
            if (!name_node || !result)
            {
                fail(Error::Conflict, "deduction guide shape");
            }
            auto sym = canonical_type_template(
                single_name(tree, tree.simple_identifier(name_node), scope)
            );
            auto res_sym = canonical_type_template(
                type_template_symbol(tree, result, scope)
            );
            bool same_scope =
                scopes_.get(sym).declaring_scope == scope
                || (namespace_scopes_.contains(scope)
                    && namespace_scopes_.contains(
                        scopes_.get(sym).declaring_scope
                    )
                    && std::ranges::any_of(
                        scopes_.existing(scope, scopes_.get(sym).name),
                        [&](SymbolId x)
                        {
                            return x == sym;
                        }
                    ));
            if ((!record_templates_.contains(sym)
                 && !ast_class_templates_.contains(sym))
                || !same_scope || res_sym != sym)
            {
                fail(
                    Error::Type,
                    "guide must name its class template in the same scope"
                );
            }
            ast_deduction_guides_[sym].push_back(
                AstDeductionGuide{
                    n,
                    alias,
                    result,
                    tree.direct(alias, "parameter-declaration-clause"),
                    head ? tree.direct(head, "requires-clause") : NodeId{},
                    tree.direct(alias, "requires-clause"),
                    scope,
                    file,
                    std::move(params)
                }
            );
            publish(
                name_node,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(sym).syntax)
            );
            publish(
                result,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(sym).syntax)
            );
            return;
        }
        if (tree.get(alias).symbol == "friend-type-declaration")
        {
            if (auto owner_it = active_record_member_scopes_.find(scope);
                owner_it != active_record_member_scopes_.end())
            {
                if (auto flist =
                        tree.direct(alias, "friend-type-specifier-list"))
                {
                    for (auto fe : tree.collect(
                             flist,
                             "friend-type-specifier",
                             opt_.max_region_nodes
                         ))
                    {
                        auto ts = tree.tokens(fe, 16);
                        if (!ts.empty()
                            && tree.get(ts.back()).token == Token::Identifier)
                        {
                            auto fnd = lookup(
                                scope,
                                tree.identifier(ts.back()),
                                tree.get(ts.back()).span.range.begin
                            );
                            if (fnd.status == Status::Valid
                                && !fnd.symbols.empty())
                            {
                                auto fsym = canonical_type_template(
                                    fnd.symbols.front()
                                );
                                template_friends_[owner_it->second].insert(
                                    fsym
                                );
                            }
                        }
                    }
                }
            }
            return;
        }
        if (tree.get(alias).symbol == "nodeclspec-function-declaration")
        {
            auto dn = tree.direct(alias, "declarator");
            auto names =
                dn ? tree.collect(dn, "declarator-id", opt_.max_region_nodes)
                   : std::vector<NodeId>{};
            if (!names.empty()
                && !tree.collect(names.front(), "conversion-function-id", 2)
                        .empty())
            {
                std::string fname = "$conv_" + std::to_string(n.slot);
                Declaration d{
                    fname,
                    NameKind::Template,
                    types_.nominal(TypeKind::Dependent, n),
                    n,
                    file,
                    std::max(
                        tree.get(n).span.range.end(),
                        scopes_.watermark_of(scope)
                    )
                };
                d.function_template = true;
                auto sym            = scopes_.declare(scope, std::move(d));
                if (files_.at(file).active_consteval) immediate_functions_.insert(sym);
                ast_function_templates_.emplace(
                    sym,
                    AstFunctionTemplate{
                        n,
                        alias,
                        NodeId{},
                        head ? tree.direct(head, "requires-clause") : NodeId{},
                        tree.direct(alias, "requires-clause"),
                        scope,
                        file,
                        std::move(params)
                    }
                );
                register_template_entity(sym, alloc_template_entity(n.slot));
                template_environments_.try_emplace(sym, scope.slot);
                return;
            }
        }
        fail(Error::Unsupported, "AST template form not recognized");
    }

    void Session::alias_template(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    explicit_specialization
    )
    {
        auto head         = tree.direct(n, "template-head"),
             declaration  = tree.direct(n, "declaration"),
             concept_decl = tree.direct(n, "concept-definition");
        if (concept_decl)
        {
            declaration = concept_decl;
        }
        if ((!head && !explicit_specialization) || !declaration)
        {
            fail(Error::Conflict, "missing template head or declaration");
        }
        // Route rich C++26 alias/class/function/variable templates directly to
        // the AST template engine
        {
            auto al = unwrap_decl(tree, declaration);
            if (auto sp = tree.direct(al, "decl-specifier-seq"))
                for (auto t : tree.collect(sp, "function-specifier", opt_.max_region_nodes))
                    if (tree.spelling(t) == "virtual")
                        fail(Error::Type, "member function template cannot be virtual");
            if (tree.get(al).symbol == "friend-type-declaration"
                || tree.get(al).symbol == "nodeclspec-function-declaration")
            {
                register_ast_template(tree, n, scope, explicit_specialization);
                return;
            }
            if (!tree.collect(al, "conversion-function-id", 2).empty())
            {
                register_ast_template(tree, n, scope, explicit_specialization);
                return;
            }
            if (tree.get(al).symbol == "alias-declaration")
            {
                auto arhs = tree.direct(al, "defining-type-id");
                // A direct application F<T> of a template-template parameter
                // has a symbolic plan, including default arguments. Use it
                // before falling back to the general AST instantiator.
                auto ids = arhs ? tree.collect(arhs, "simple-template-id", opt_.max_region_nodes) : std::vector<NodeId>{};
                // Indexed packs may select a class template. The symbolic
                // InstantiateUnaryAlias opcode only accepts alias plans.
                bool direct_application = head && ids.size() == 1
                    && tree.collect(arhs, "pack-index-template-name", opt_.max_region_nodes).empty()
                    && tree.get(ids.front()).span.range == tree.get(arhs).span.range
                    && !tree.collect(head, "type-tt-parameter", opt_.max_region_nodes).empty();
                if (arhs && !direct_application
                    && (!tree.collect(
                                 arhs,
                                 "simple-template-id",
                                 opt_.max_region_nodes
                        )
                             .empty()
                        || !tree.collect(
                                    arhs,
                                    "typename-specifier",
                                    opt_.max_region_nodes
                        )
                                .empty()
                        || !tree.collect(
                                    arhs,
                                    "decltype-specifier",
                                    opt_.max_region_nodes
                        )
                                .empty()
                        || !tree.collect(
                                    arhs,
                                    "pack-index-template-name",
                                    opt_.max_region_nodes
                        )
                                .empty()))
                {
                    register_ast_template(
                        tree,
                        n,
                        scope,
                        explicit_specialization
                    );
                    return;
                }
            }
            if (tree.get(al).symbol == "function-definition")
            {
                if (active_record_member_scopes_.contains(scope))
                {
                    register_ast_template(
                        tree,
                        n,
                        scope,
                        explicit_specialization
                    );
                    return;
                }
                auto fsp = tree.direct(al, "decl-specifier-seq");
                if (fsp
                    && (std::ranges::any_of(
                            tree.tokens(fsp, 64),
                            [&](NodeId tk)
                            {
                                return tree.get(tk).token == Token::KwFriend;
                            }
                        )
                        || !tree.collect(
                                    fsp,
                                    "simple-template-id",
                                    opt_.max_region_nodes
                        )
                                .empty()
                        || !tree.collect(
                                    fsp,
                                    "typename-specifier",
                                    opt_.max_region_nodes
                        )
                                .empty()
                        || !tree.collect(
                                    fsp,
                                    "decltype-specifier",
                                    opt_.max_region_nodes
                        )
                                .empty()))
                {
                    register_ast_template(
                        tree,
                        n,
                        scope,
                        explicit_specialization
                    );
                    return;
                }
                if (auto fdn = tree.direct(al, "declarator"))
                {
                    auto fdids = tree.collect(
                        fdn,
                        "declarator-id",
                        opt_.max_region_nodes
                    );
                    if (!fdids.empty())
                    {
                        auto qts = tree.tokens(fdids.front(), 64);
                        if (std::ranges::any_of(
                                qts,
                                [&](auto t)
                                {
                                    return tree.get(t).token
                                           == Token::ScopeResolution;
                                }
                            ))
                        {
                            register_ast_template(
                                tree,
                                n,
                                scope,
                                explicit_specialization
                            );
                            return;
                        }
                    }
                }
            }
            if (tree.get(al).symbol == "simple-declaration")
            {
                if (auto il = tree.direct(al, "init-declarator-list"))
                {
                    auto items = tree.collect(
                        il,
                        "init-declarator",
                        opt_.max_region_nodes
                    );
                    if (items.size() == 1
                        && !tree.direct(items[0], "initializer")
                        && !tree.collect(
                                    items[0],
                                    "parameters-and-qualifiers",
                                    opt_.max_region_nodes
                        )
                                .empty())
                    {
                        register_ast_template(
                            tree,
                            n,
                            scope,
                            explicit_specialization
                        );
                        return;
                    }
                    auto fsp = tree.direct(al, "decl-specifier-seq");
                    if (fsp
                        && (!tree.collect(
                                     fsp,
                                     "simple-template-id",
                                     opt_.max_region_nodes
                            )
                                 .empty()
                            || !tree.collect(
                                        fsp,
                                        "typename-specifier",
                                        opt_.max_region_nodes
                            )
                                    .empty()
                            || !tree.collect(
                                        fsp,
                                        "decltype-specifier",
                                        opt_.max_region_nodes
                            )
                                    .empty()))
                    {
                        register_ast_template(
                            tree,
                            n,
                            scope,
                            explicit_specialization
                        );
                        return;
                    }
                }
                if (auto st = tree.direct(al, "standalone-type-declaration"))
                {
                    if (auto rec = tree.direct(st, "class-specifier"))
                    {
                        // Route class templates with default template args,
                        // bases, methods, or nested types directly to AST
                        // engine
                        if (head && !explicit_specialization)
                        {
                            bool has_default = false;
                            for (auto ht :
                                 tree.tokens(head, opt_.max_region_nodes))
                            {
                                if (tree.get(ht).token == Token::Assign)
                                {
                                    has_default = true;
                                    break;
                                }
                            }
                            if (has_default)
                            {
                                register_ast_template(
                                    tree,
                                    n,
                                    scope,
                                    explicit_specialization
                                );
                                return;
                            }
                        }
                        if (!tree.collect(
                                     rec,
                                     "function-definition",
                                     opt_.max_region_nodes
                            )
                                 .empty()
                            || !tree.collect(
                                        rec,
                                        "standalone-type-declaration",
                                        opt_.max_region_nodes
                            )
                                    .empty()
                            || !tree.collect(
                                        rec,
                                        "alias-declaration",
                                        opt_.max_region_nodes
                            )
                                    .empty()
                            || !tree.collect(
                                        rec,
                                        "template-declaration",
                                        opt_.max_region_nodes
                            )
                                    .empty())
                        {
                            register_ast_template(
                                tree,
                                n,
                                scope,
                                explicit_specialization
                            );
                            return;
                        }
                        auto ch = tree.direct(rec, "class-head");
                        auto chn =
                            ch ? tree.direct(ch, "class-head-name") : NodeId{};
                        if (chn)
                        {
                            if (auto sid =
                                    tree.direct(chn, "simple-template-id"))
                            {
                                if (auto tn = tree.direct(sid, "template-name"))
                                {
                                    auto tok = tree.simple_identifier(tn);
                                    auto f   = lookup(
                                        scope,
                                        tree.identifier(tok),
                                        tree.get(tok).span.range.begin
                                    );
                                    if (f.status == Status::Valid
                                        && f.symbols.size() == 1
                                        && ast_class_templates_.contains(
                                            f.symbols.front()
                                        ))
                                    {
                                        register_ast_template(
                                            tree,
                                            n,
                                            scope,
                                            explicit_specialization
                                        );
                                        return;
                                    }
                                }
                            }
                        }
                        if (ch && tree.direct(ch, "base-clause"))
                        {
                            register_ast_template(
                                tree,
                                n,
                                scope,
                                explicit_specialization
                            );
                            return;
                        }
                    }
                    else if (tree.direct(st, "elaborated-type-specifier"))
                    {
                        register_ast_template(
                            tree,
                            n,
                            scope,
                            explicit_specialization
                        );
                        return;
                    }
                }
                else if (tree.get(al).symbol == "deduction-guide")
                {
                    register_ast_template(
                        tree,
                        n,
                        scope,
                        explicit_specialization
                    );
                    return;
                }
            }
        }
        auto inner = scopes_.create(tree.get(n).span.file, scope);
        try
        {
            auto head_constraint =
                head ? tree.direct(head, "requires-clause") : NodeId{};
            auto   alias = unwrap_decl(tree, declaration);
            NodeId record{};
            if (tree.get(alias).symbol == "simple-declaration")
            {
                auto standalone =
                    tree.direct(alias, "standalone-type-declaration");
                if (standalone)
                {
                    record = tree.direct(standalone, "class-specifier");
                }
            }
            bool fn       = tree.get(alias).symbol == "function-definition";
            bool variable = !record && !fn && !concept_decl
                            && tree.get(alias).symbol == "simple-declaration";
            if (explicit_specialization && !record && !variable)
            {
                fail(
                    Error::Unsupported,
                    "explicit specialization currently supports class "
                    "definitions only"
                );
            }
            if (head_constraint && !fn)
            {
                fail(
                    Error::Unsupported,
                    "constraints on non-function templates"
                );
            }
            if (!record && !fn && !concept_decl && !variable
                && tree.get(alias).symbol != "alias-declaration")
            {
                fail(
                    Error::Unsupported,
                    "variable template or specialization source lowering"
                );
            }
            std::uint64_t const   tpl_entity = alloc_template_entity(n.slot);
            templates::Definition plan;
            plan.entity   = tpl_entity;
            plan.revision = 1;
            std::map<NodeId, std::uint32_t>   slots;
            std::map<SymbolId, std::uint32_t> value_slots, pack_slots,
                template_slots;
            std::set<NodeId>                     pack_entities;
            std::vector<TemplateParameterSource> parameter_sources;
            auto                                 list =
                head ? tree.direct(head, "template-parameter-list") : NodeId{};
            if (!list && !explicit_specialization)
            {
                fail(Error::Conflict, "missing template parameter list");
            }
            auto closed_type = [&](TypeId id)
            {
                std::vector<TypeId> todo{id};
                std::size_t         budget = opt_.max_region_nodes;
                while (!todo.empty())
                {
                    if (!budget--)
                    {
                        fail(Error::Budget, "dependent type check");
                    }
                    auto t = types_.get(todo.back());
                    todo.pop_back();
                    if (t.kind == TypeKind::Dependent)
                    {
                        return false;
                    }
                    if (t.element)
                    {
                        todo.push_back(t.element);
                    }
                    for (auto p : t.parameters)
                    {
                        todo.push_back(p);
                    }
                }
                return true;
            };
            for (auto p : list ? tree.collect(
                                     list,
                                     "template-parameter",
                                     opt_.templates.arguments
                                 )
                               : std::vector<NodeId>{})
            {
                auto slot = std::uint32_t(plan.parameters.size());
                if (auto tp = tree.direct(p, "type-parameter"))
                {
                    auto k = tree.tokens(tp, 4096);
                    bool unnamed_type =
                        (k.size() == 1
                         || (k.size() == 2
                             && tree.get(k[1]).token == Token::Ellipsis))
                        && (tree.spelling(k[0]) == "typename"
                            || tree.spelling(k[0]) == "class");
                    bool is_pack =
                        unnamed_type
                            ? (k.size() == 2)
                            : (k.size() == 3
                               && tree.get(k[1]).token == Token::Ellipsis);
                    auto     name_index = is_pack ? 2u : 1u;
                    SymbolId constraint_symbol{};
                    if (auto tc = tree.direct(tp, "type-constraint"))
                    {
                        if (!fn || k.size() != 2
                            || tree.get(k[0]).token != Token::Identifier
                            || tree.get(k[1]).token != Token::Identifier
                            || tree.tokens(tc, 2).size() != 1)
                        {
                            fail(
                                Error::Unsupported,
                                "only simple constrained function type "
                                "parameters supported"
                            );
                        }
                        constraint_symbol = single_name(tree, k[0], inner);
                        if (!concepts_.contains(constraint_symbol)
                            || concepts_.at(constraint_symbol).parameters.size()
                                   != 1
                            || concepts_.at(constraint_symbol)
                                       .parameters[0]
                                       .parameter.kind
                                   != templates::ArgKind::Type)
                        {
                            fail(
                                Error::Unsupported,
                                "constrained parameter requires unary type "
                                "concept"
                            );
                        }
                    }
                    else if (
                        !unnamed_type
                        && (k.size() <= name_index
                            || tree.get(k[name_index]).token
                                   != Token::Identifier
                            || (tree.spelling(k[0]) != "typename"
                                && tree.spelling(k[0]) != "class"))
                    )
                    {
                        fail(
                            Error::Unsupported,
                            "pack or unnamed template parameter"
                        );
                    }
                    auto ty = types_.nominal(TypeKind::Dependent, tp);
                    slots.emplace(tp, slot);
                    templates::Parameter param{
                        templates::ArgKind::Type,
                        {},
                        is_pack
                    };
                    NodeId default_syntax_node{};
                    if (!unnamed_type && !is_pack && k.size() != 2)
                    {
                        auto def = tree.direct(tp, "type-id");
                        if (!def || k.size() < 4 || tree.spelling(k[2]) != "=")
                        {
                            fail(
                                Error::Unsupported,
                                "template parameter shape"
                            );
                        }
                        auto t = type_id(tree, def, inner);
                        if (closed_type(t))
                        {
                            param.default_value =
                                templates::Argument::type_arg(t);
                        }
                        else if (!concept_decl)
                        {
                            fail(
                                Error::Unsupported,
                                "dependent default argument"
                            );
                        }
                        default_syntax_node = def;
                    }
                    plan.parameters.push_back(param);
                    auto        token = unnamed_type ? k[0] : k[name_index];
                    std::string pname = unnamed_type
                                            ? ("$anon" + std::to_string(slot))
                                            : tree.identifier(token);
                    parameter_sources.push_back(
                        {token,
                         tp,
                         param,
                         constraint_symbol,
                         false,
                         false,
                         default_syntax_node}
                    );
                    auto sym = scopes_.declare(
                        inner,
                        {std::move(pname),
                         NameKind::Type,
                         ty,
                         tp,
                         tree.get(token).span.file,
                         tree.get(tp).span.range.end()}
                    );
                    if (is_pack)
                    {
                        pack_slots.emplace(sym, slot);
                        pack_entities.insert(tp);
                    }
                }
                else if (auto vp = tree.direct(p, "parameter-declaration"))
                {
                    auto spec = specifiers(
                        tree,
                        tree.direct(vp, "decl-specifier-seq"),
                        inner
                    );
                    if (spec.cv != CV::None || spec.automatic || spec.constant
                        || spec.immediate || spec.constinit_ || spec.typedef_
                        || spec.external || spec.static_)
                    {
                        fail(Error::Unsupported, "NTTP specifier");
                    }
                    auto dn = tree.direct(vp, "declarator");
                    auto ds =
                        dn ? tree.tokens(dn, 4096) : std::vector<NodeId>{};
                    bool is_pack =
                        ds.size() == 2
                        && tree.get(ds[0]).token == Token::Ellipsis
                        && tree.get(ds[1]).token == Token::Identifier;
                    auto dec = is_pack ? Decl{ds[1], spec.type, {}}
                                       : declarator(tree, dn, spec.type, inner);
                    bool meta =
                        dec.type
                        && types_.get(dec.type).kind == TypeKind::MetaInfo;
                    if (!dec.name_token
                        || (!types_.integral(dec.type) && !meta))
                    {
                        fail(
                            Error::Unsupported,
                            "non-integral or unnamed NTTP"
                        );
                    }
                    if (meta
                        && (is_pack || types_.get(dec.type).cv != CV::None))
                    {
                        fail(
                            Error::Unsupported,
                            "reflection NTTP pack or qualified type"
                        );
                    }
                    templates::Parameter param{
                        meta ? templates::ArgKind::Meta
                             : templates::ArgKind::Value,
                        {},
                        is_pack,
                        dec.type
                    };
                    if (auto init = tree.direct(vp, "initializer-clause"))
                    {
                        param.default_value = value_argument(tree, init, inner);
                    }
                    plan.parameters.push_back(param);
                    auto token = dec.name_token;
                    parameter_sources.push_back({token, vp, param});
                    auto sym = scopes_.declare(
                        inner,
                        {tree.identifier(token),
                         NameKind::Variable,
                         dec.type,
                         vp,
                         tree.get(token).span.file,
                         tree.get(vp).span.range.end()}
                    );
                    if (is_pack)
                    {
                        pack_slots.emplace(sym, slot);
                    }
                    else
                    {
                        value_slots.emplace(sym, slot);
                    }
                }
                else if (auto tt = tree.direct(p, "type-tt-parameter"))
                {
                    if (record || fn || concept_decl || variable)
                    {
                        fail(
                            Error::Unsupported,
                            "template-template parameters currently supported "
                            "in alias plans"
                        );
                    }
                    auto th  = tree.direct(tt, "template-head"),
                         key = tree.direct(tt, "type-parameter-key");
                    if (!th || !key || tree.direct(th, "requires-clause"))
                    {
                        fail(
                            Error::Unsupported,
                            "template-template parameter head"
                        );
                    }
                    auto inner_list =
                        tree.direct(th, "template-parameter-list");
                    auto ps = inner_list ? tree.collect(
                                               inner_list,
                                               "template-parameter",
                                               opt_.max_region_nodes
                                           )
                                         : std::vector<NodeId>{};
                    if (ps.size() != 1)
                    {
                        fail(
                            Error::Unsupported,
                            "only unary type template parameters supported"
                        );
                    }
                    auto tp = tree.direct(ps.front(), "type-parameter");
                    if (!tp)
                    {
                        fail(
                            Error::Unsupported,
                            "template-template parameter signature"
                        );
                    }
                    auto ts = tree.tokens(tp, opt_.max_region_nodes);
                    if (ts.empty() || ts.size() > 2
                        || (tree.get(ts.front()).token != Token::KwClass
                            && tree.get(ts.front()).token != Token::KwTypename)
                        || (ts.size() == 2
                            && tree.get(ts.back()).token != Token::Identifier))
                    {
                        fail(
                            Error::Unsupported,
                            "template-template parameter signature"
                        );
                    }
                    auto k       = tree.tokens(tt, 256);
                    auto key_end = tree.get(key).span.range.end();
                    auto nt      = std::ranges::find_if(
                        k,
                        [&](auto t)
                        {
                            return tree.get(t).span.range.begin >= key_end;
                        }
                    );
                    bool is_pack =
                        nt != k.end() && tree.get(*nt).token == Token::Ellipsis;
                    if (is_pack)
                    {
                        ++nt;
                    }
                    if (nt == k.end()
                        || tree.get(*nt).token != Token::Identifier)
                    {
                        fail(
                            Error::Unsupported,
                            "named template-template parameter required"
                        );
                    }
                    auto                 token = *nt;
                    templates::Parameter param{
                        templates::ArgKind::Template,
                        {},
                        is_pack
                    };
                    if (auto def = tree.direct(tt, "type-tt-parameter-default"))
                    {
                        if (is_pack)
                        {
                            fail(
                                Error::Type,
                                "template parameter pack cannot have a default"
                            );
                        }
                        auto name = tree.direct(def, "template-name");
                        if (!name || tree.direct(def, "nested-name-specifier"))
                        {
                            fail(
                                Error::Unsupported,
                                "qualified template-template default"
                            );
                        }
                        auto sym = single_name(
                            tree,
                            tree.simple_identifier(name),
                            inner
                        );
                        if (!unary_alias_templates_.contains(sym))
                        {
                            fail(
                                Error::Unsupported,
                                "default requires unary alias template"
                            );
                        }
                        param.default_value = templates::Argument::template_arg(
                            template_ids_.at(sym)
                        );
                        publish(
                            def,
                            st::Field(st::Facet::Binding),
                            st::Value::node(scopes_.get(sym).syntax)
                        );
                    }
                    plan.parameters.push_back(param);
                    parameter_sources.push_back({token, tt, param});
                    auto sym = scopes_.declare(
                        inner,
                        {tree.identifier(token),
                         NameKind::Template,
                         types_.nominal(TypeKind::Dependent, tt),
                         tt,
                         tree.get(token).span.file,
                         tree.get(tt).span.range.end()}
                    );
                    template_slots.emplace(sym, slot);
                    if (is_pack)
                    {
                        pack_slots.emplace(sym, slot);
                    }
                }
                else if (auto vt = tree.direct(p, "variable-tt-parameter"))
                {
                    if (!fn && !concept_decl)
                    {
                        fail(
                            Error::Unsupported,
                            "variable template parameters currently require a "
                            "concept or function template"
                        );
                    }
                    auto th   = tree.direct(vt, "template-head");
                    auto list = th ? tree.direct(th, "template-parameter-list")
                                   : NodeId{};
                    auto ps   = list ? tree.collect(
                                           list,
                                           "template-parameter",
                                           opt_.max_region_nodes
                                       )
                                     : std::vector<NodeId>{};
                    if (ps.size() != 1 || tree.direct(th, "requires-clause"))
                    {
                        fail(
                            Error::Unsupported,
                            "variable template parameter requires unary type "
                            "signature"
                        );
                    }
                    auto tp = tree.direct(ps.front(), "type-parameter");
                    auto ts = tp ? tree.tokens(tp, 8) : std::vector<NodeId>{};
                    if (ts.size() != 1
                        || (tree.get(ts.front()).token != Token::KwClass
                            && tree.get(ts.front()).token != Token::KwTypename))
                    {
                        fail(
                            Error::Unsupported,
                            "variable template parameter requires anonymous "
                            "unary type signature"
                        );
                    }
                    auto k   = tree.tokens(vt, 256);
                    auto key = std::ranges::find_if(
                        k,
                        [&](auto t)
                        {
                            return tree.get(t).token == Token::KwAuto;
                        }
                    );
                    if (key == k.end() || std::next(key) == k.end()
                        || tree.get(*std::next(key)).token != Token::Identifier)
                    {
                        fail(
                            Error::Unsupported,
                            "named non-pack variable template parameter "
                            "required"
                        );
                    }
                    auto                 token = *std::next(key);
                    templates::Parameter param{templates::ArgKind::Template};
                    if (auto def = tree.direct(vt, "template-name"))
                    {
                        if (tree.direct(vt, "nested-name-specifier"))
                        {
                            fail(
                                Error::Unsupported,
                                "qualified variable template default"
                            );
                        }
                        auto target = single_name(
                            tree,
                            tree.simple_identifier(def),
                            inner
                        );
                        param.default_value =
                            variable_template_argument(target);
                        (void)unary_variable_template_argument(
                            *param.default_value
                        );
                        publish(
                            def,
                            st::Field(st::Facet::Binding),
                            st::Value::node(scopes_.get(target).syntax)
                        );
                    }
                    plan.parameters.push_back(param);
                    parameter_sources.push_back(
                        {token, vt, param, {}, false, true}
                    );
                    (void)scopes_.declare(
                        inner,
                        {tree.identifier(token),
                         NameKind::Template,
                         types_.nominal(TypeKind::Dependent, vt),
                         vt,
                         tree.get(token).span.file,
                         tree.get(vt).span.range.end()}
                    );
                }
                else if (auto ct = tree.direct(p, "concept-tt-parameter"))
                {
                    if (!concept_decl && !fn)
                    {
                        fail(
                            Error::Unsupported,
                            "concept template parameters currently require a "
                            "concept or function template"
                        );
                    }
                    auto inner_list =
                        tree.direct(ct, "template-parameter-list");
                    auto ps =
                        inner_list
                            ? tree.collect(inner_list, "template-parameter", 2)
                            : std::vector<NodeId>{};
                    if (ps.size() != 1)
                    {
                        fail(
                            Error::Unsupported,
                            "concept template parameter must be unary"
                        );
                    }
                    auto tp = tree.direct(ps.front(), "type-parameter");
                    auto ts = tp ? tree.tokens(tp, 8) : std::vector<NodeId>{};
                    if (ts.size() != 1
                        || (tree.get(ts.front()).token != Token::KwClass
                            && tree.get(ts.front()).token != Token::KwTypename))
                    {
                        fail(
                            Error::Unsupported,
                            "concept template parameter requires anonymous "
                            "unary type signature"
                        );
                    }
                    auto k   = tree.tokens(ct, 256);
                    auto key = std::ranges::find_if(
                        k,
                        [&](auto t)
                        {
                            return tree.get(t).token == Token::KwConcept;
                        }
                    );
                    if (key == k.end() || std::next(key) == k.end()
                        || tree.get(*std::next(key)).token != Token::Identifier)
                    {
                        fail(
                            Error::Unsupported,
                            "named non-pack concept template parameter required"
                        );
                    }
                    auto                 token = *std::next(key);
                    templates::Parameter param{templates::ArgKind::Template};
                    if (auto def = tree.direct(ct, "template-name"))
                    {
                        if (tree.direct(ct, "nested-name-specifier"))
                        {
                            fail(
                                Error::Unsupported,
                                "qualified concept template default"
                            );
                        }
                        auto target = single_name(
                            tree,
                            tree.simple_identifier(def),
                            inner
                        );
                        param.default_value = concept_argument(target);
                        (void)unary_concept_argument(*param.default_value);
                        publish(
                            def,
                            st::Field(st::Facet::Binding),
                            st::Value::node(scopes_.get(target).syntax)
                        );
                    }
                    plan.parameters.push_back(param);
                    parameter_sources.push_back({token, ct, param, {}, true});
                    (void)scopes_.declare(
                        inner,
                        {tree.identifier(token),
                         NameKind::Concept,
                         types_.builtin(Builtin::Bool),
                         ct,
                         tree.get(token).span.file,
                         tree.get(ct).span.range.end()}
                    );
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "template-template parameter source lowering"
                    );
                }
            }
            if (!fn && !explicit_specialization)
            {
                bool seen_def = false;
                for (auto& ps : parameter_sources)
                {
                    if (ps.parameter.default_value)
                    {
                        seen_def = true;
                    }
                    else if (seen_def && !ps.parameter.pack)
                    {
                        fail(
                            Error::Type,
                            "template parameter missing default argument"
                        );
                    }
                }
            }
            if (variable)
            {
                bool bad_var_pack = false;
                for (std::size_t pi = 0; pi < parameter_sources.size(); ++pi)
                {
                    auto& p = parameter_sources[pi].parameter;
                    if (p.kind == templates::ArgKind::Template)
                    {
                        bad_var_pack = true;
                        break;
                    }
                    if (p.pack
                        && (pi + 1 != parameter_sources.size()
                            || p.kind != templates::ArgKind::Type))
                    {
                        bad_var_pack = true;
                        break;
                    }
                }
                if (parameter_sources.empty() || bad_var_pack)
                {
                    fail(
                        Error::Unsupported,
                        "variable template requires fixed type or integral "
                        "value parameters"
                    );
                }
                auto sp   = tree.direct(alias, "decl-specifier-seq"),
                     list = tree.direct(alias, "init-declarator-list");
                if (!sp || !list
                    || tree.direct(alias, "attribute-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "variable template declaration shape"
                    );
                }
                auto items = tree.collect(list, "init-declarator", 2);
                if (items.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "single variable template declarator required"
                    );
                }
                auto dn   = tree.direct(items[0], "declarator"),
                     init = tree.direct(items[0], "initializer");
                if (!dn || !init)
                {
                    fail(
                        Error::Unsupported,
                        "variable template requires initializer"
                    );
                }
                auto spec = specifiers(tree, sp, inner);
                if (!spec.constant || spec.automatic || spec.immediate
                    || spec.constinit_ || spec.typedef_ || spec.external
                    || spec.static_ || contains(spec.cv, CV::Volatile)
                    || !spec.type || !types_.arithmetic(spec.type))
                {
                    fail(
                        Error::Unsupported,
                        "variable template requires fixed arithmetic constexpr "
                        "type"
                    );
                }
                if (types_.floating(spec.type))
                {
                    (void)float_width(spec.type);
                }
                auto dec = declarator(tree, dn, spec.type, inner);
                if (!dec.name_token || dec.type != spec.type
                    || !scopes_.existing(inner, tree.identifier(dec.name_token))
                            .empty())
                {
                    fail(
                        Error::Type,
                        "variable template declarator must name a scalar object"
                    );
                }
                auto value = initializer_expression(tree, init);
                if (!value.expression || value.list || value.paren)
                {
                    fail(
                        Error::Unsupported,
                        "variable template requires scalar expression "
                        "initializer"
                    );
                }
                std::set<std::string> parameter_names;
                for (auto& param : parameter_sources)
                {
                    if (tree.get(param.token).token == Token::Identifier)
                    {
                        parameter_names.insert(tree.identifier(param.token));
                    }
                }
                ParameterPackContext var_pack_ctx(*this, pack_entities);
                check_independent_constraint(
                    tree,
                    value.expression,
                    inner,
                    parameter_names
                );
                auto type = types_.qualify(spec.type, CV::Const);
                scopes_.close(inner);
                auto sym = scopes_.declare(
                    scope,
                    {tree.identifier(dec.name_token),
                     NameKind::Template,
                     type,
                     n,
                     tree.get(n).span.file,
                     tree.get(n).span.range.end()}
                );
                variable_templates_.emplace(
                    sym,
                    VariableTemplate{
                        n,
                        value.expression,
                        scope,
                        type,
                        std::move(parameter_sources)
                    }
                );
                if (!variable_template_entities_.emplace(tpl_entity, sym)
                         .second)
                {
                    fail(
                        Error::Conflict,
                        "duplicate variable template identity"
                    );
                }
                publish_type(n, type);
                return;
            }
            if (concept_decl)
            {
                if (head_constraint
                    || tree.direct(concept_decl, "attribute-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "constrained or attributed concept definition"
                    );
                }
                auto k    = tree.kids(concept_decl);
                auto expr = tree.direct(concept_decl, "constraint-expression");
                if (k.size() != 5 || !expr
                    || tree.get(k[1]).token != Token::Identifier)
                {
                    fail(Error::Unsupported, "concept definition shape");
                }
                auto                  token = k[1];
                std::set<std::string> parameter_names;
                for (auto& param : parameter_sources)
                {
                    parameter_names.insert(tree.identifier(param.token));
                }
                if (pack_slots.empty()
                    && tree.collect(
                               expr,
                               "requires-expression",
                               opt_.max_region_nodes
                    )
                           .empty()
                    && tree.collect(
                               expr,
                               "simple-template-id",
                               opt_.max_region_nodes
                    )
                           .empty())
                {
                    check_independent_constraint(
                        tree,
                        expr,
                        inner,
                        parameter_names
                    );
                }
                scopes_.close(inner);
                auto sym = scopes_.declare(
                    scope,
                    {tree.identifier(token),
                     NameKind::Concept,
                     types_.builtin(Builtin::Bool),
                     n,
                     tree.get(n).span.file,
                     tree.get(n).span.range.end()}
                );
                concepts_.emplace(
                    sym,
                    ConceptDefinition{
                        n,
                        expr,
                        scope,
                        std::move(parameter_sources)
                    }
                );
                if (!concept_entities_.emplace(tpl_entity, sym).second)
                {
                    fail(Error::Conflict, "duplicate concept identity");
                }
                return;
            }
            auto rhs = record || fn ? NodeId{}
                                    : tree.direct(alias, "defining-type-id");
            if (!record && !fn && !rhs)
            {
                fail(Error::Conflict, "missing alias RHS");
            }
            std::uint32_t next     = std::uint32_t(plan.parameters.size());
            auto          allocate = [&]
            {
                if (next >= opt_.templates.slots_per_instance)
                {
                    fail(Error::Budget, "alias plan slot budget");
                }
                return next++;
            };
            auto constant = [&](templates::Argument a)
            {
                auto dst = allocate();
                if (plan.constants.size() >= opt_.templates.arguments)
                {
                    fail(Error::Budget, "alias plan constant budget");
                }
                auto i = std::uint32_t(plan.constants.size());
                plan.constants.push_back(a);
                plan.code.push_back(
                    {.op = templates::Op::Constant, .dst = dst, .aux = i}
                );
                return dst;
            };
            std::map<TypeId, std::uint32_t> lowered;
            auto lower = [&](auto&& self, TypeId id) -> std::uint32_t
            {
                Depth guard(*this);
                if (auto it = lowered.find(id); it != lowered.end())
                {
                    return it->second;
                }
                auto&         t   = types_.get(id);
                std::uint32_t dst = 0;
                if (t.kind == TypeKind::Dependent)
                {
                    if (pack_entities.contains(t.entity))
                    {
                        fail(Error::Type, "unexpanded type parameter pack");
                    }
                    auto it = slots.find(t.entity);
                    if (it == slots.end())
                    {
                        fail(Error::Unsupported, "external dependent type");
                    }
                    dst = it->second;
                    if (t.cv != CV::None)
                    {
                        auto r = allocate();
                        plan.code.push_back(
                            {.op        = templates::Op::Qualify,
                             .dst       = r,
                             .a         = dst,
                             .immediate = unsigned(t.cv)}
                        );
                        dst = r;
                    }
                }
                else if (
                    t.kind == TypeKind::Pointer
                    || t.kind == TypeKind::LReference
                    || t.kind == TypeKind::RReference
                )
                {
                    auto a = self(self, t.element);
                    dst    = allocate();
                    auto op =
                        t.kind == TypeKind::Pointer ? templates::Op::Pointer
                        : t.kind == TypeKind::LReference ? templates::Op::LRef
                                                         : templates::Op::RRef;
                    plan.code.push_back({.op = op, .dst = dst, .a = a});
                    if (t.cv != CV::None)
                    {
                        auto r = allocate();
                        plan.code.push_back(
                            {.op        = templates::Op::Qualify,
                             .dst       = r,
                             .a         = dst,
                             .immediate = unsigned(t.cv)}
                        );
                        dst = r;
                    }
                }
                else if (t.kind == TypeKind::Array)
                {
                    if (!t.extent)
                    {
                        fail(Error::Unsupported, "unknown bound alias array");
                    }
                    auto a     = self(self, t.element);
                    auto u     = types_.builtin(Builtin::ULongLong);
                    auto bound = constant(
                        templates::Argument::value_arg(
                            u,
                            Integer::make(types_.integral(u)->format, t.extent)
                        )
                    );
                    dst = allocate();
                    plan.code.push_back(
                        {.op  = templates::Op::Array,
                         .dst = dst,
                         .a   = a,
                         .b   = bound}
                    );
                }
                else if (closed_type(id))
                {
                    dst = constant(templates::Argument::type_arg(id));
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "alias template result form not lowered"
                    );
                }
                lowered.emplace(id, dst);
                return dst;
            };
            auto symbolic_value = [&](NodeId node)
            {
                auto ts = tree.tokens(node, opt_.max_region_nodes);
                if (ts.size() == 5 && tree.spelling(ts[0]) == "sizeof"
                    && tree.spelling(ts[1]) == "..."
                    && tree.spelling(ts[2]) == "("
                    && tree.spelling(ts[4]) == ")")
                {
                    auto sym = single_name(tree, ts[3], inner);
                    auto it  = pack_slots.find(sym);
                    if (it == pack_slots.end())
                    {
                        fail(
                            Error::Type,
                            "sizeof... requires a parameter pack"
                        );
                    }
                    auto dst = allocate();
                    plan.code.push_back(
                        {.op  = templates::Op::PackSize,
                         .dst = dst,
                         .a   = it->second}
                    );
                    return dst;
                }
                if (ts.size() == 1
                    && tree.get(ts[0]).token == Token::Identifier)
                {
                    auto sym = single_name(tree, ts[0], inner);
                    if (auto it = value_slots.find(sym);
                        it != value_slots.end())
                    {
                        return it->second;
                    }
                }
                for (auto tok : ts)
                {
                    if (tree.get(tok).token == Token::Identifier)
                    {
                        auto sym = single_name(tree, tok, inner);
                        if (value_slots.contains(sym)
                            || pack_slots.contains(sym))
                        {
                            fail(
                                Error::Unsupported,
                                "compound dependent value expression requires "
                                "symbolic VM lowering"
                            );
                        }
                    }
                }
                return constant(value_argument(tree, node, inner));
            };
            auto symbolic_type = [&](NodeId node)
            {
                if (!template_slots.empty())
                {
                    auto ids = tree.collect(node, "simple-template-id", 2);
                    if (!ids.empty() && ids.size() == 1
                        && tree.get(ids.front()).span.range
                               == tree.get(node).span.range)
                    {
                        auto id   = ids.front();
                        auto name = tree.direct(id, "template-name");
                        auto indexed =
                            tree.direct(name, "pack-index-template-name");
                        NodeId index{};
                        auto token = indexed
                                         ? pack_index_parts(tree, indexed).first
                                         : tree.simple_identifier(name);
                        if (indexed)
                        {
                            index = pack_index_parts(tree, indexed).second;
                        }
                        auto sym = single_name(tree, token, inner);
                        if (auto found = template_slots.find(sym);
                            found != template_slots.end())
                        {
                            auto selected = found->second;
                            if (index)
                            {
                                if (graph_->profile().version
                                    != ast::LanguageVersion::Cpp29Draft)
                                {
                                    fail(
                                        Error::Unsupported,
                                        "template pack indexing requires the "
                                        "C++29 draft profile"
                                    );
                                }
                                if (!plan.parameters[selected].pack)
                                {
                                    fail(
                                        Error::Type,
                                        "template pack index requires a pack"
                                    );
                                }
                                auto idx = symbolic_value(index);
                                auto dst = allocate();
                                plan.code.push_back(
                                    {.op  = templates::Op::PackAt,
                                     .dst = dst,
                                     .a   = selected,
                                     .b   = idx}
                                );
                                selected = dst;
                            }
                            else if (plan.parameters[selected].pack)
                            {
                                fail(
                                    Error::Type,
                                    "unexpanded template template parameter "
                                    "pack"
                                );
                            }
                            auto list =
                                tree.direct(id, "template-argument-list");
                            auto args =
                                list ? argument_items(
                                           tree,
                                           list,
                                           "template-argument-list",
                                           "template-argument"
                                       )
                                     : std::vector<std::pair<NodeId, bool>>{};
                            if (args.size() != 1 || args.front().second)
                            {
                                fail(
                                    Error::Type,
                                    "unary template-template application "
                                    "requires one type"
                                );
                            }
                            auto ty =
                                tree.direct(args.front().first, "type-id");
                            if (!ty)
                            {
                                fail(
                                    Error::Unsupported,
                                    "template-template application argument "
                                    "type"
                                );
                            }
                            auto slot = lower(lower, type_id(tree, ty, inner));
                            auto dst  = allocate();
                            plan.code.push_back(
                                {.op  = templates::Op::InstantiateUnaryAlias,
                                 .dst = dst,
                                 .a   = selected,
                                 .b   = slot}
                            );
                            publish(
                                name,
                                st::Field(st::Facet::Binding),
                                st::Value::node(scopes_.get(sym).syntax)
                            );
                            return dst;
                        }
                    }
                }
                auto ids = tree.collect(node, "pack-index-specifier", 2);
                if (!ids.empty())
                {
                    if (ids.size() != 1
                        || tree.get(ids[0]).span.range
                               != tree.get(node).span.range)
                    {
                        fail(Error::Unsupported, "modified pack index type");
                    }
                    auto [tok, index] = pack_index_parts(tree, ids[0]);
                    auto sym          = single_name(tree, tok, inner);
                    auto it           = pack_slots.find(sym);
                    if (it == pack_slots.end()
                        || plan.parameters[it->second].kind
                               != templates::ArgKind::Type)
                    {
                        fail(
                            Error::Type,
                            "pack index requires type parameter pack"
                        );
                    }
                    auto idx = symbolic_value(index), dst = allocate();
                    plan.code.push_back(
                        {.op  = templates::Op::PackAt,
                         .dst = dst,
                         .a   = it->second,
                         .b   = idx}
                    );
                    return dst;
                }
                auto spec = specifiers(tree, node, inner);
                if (spec.automatic || !spec.type)
                {
                    fail(Error::Unsupported, "dependent type placeholder");
                }
                return lower(lower, spec.type);
            };
            NodeId symbolic_name{};
            auto   symbolic = [&](auto&&        self,
                                  NodeId        node,
                                  std::uint32_t base) -> std::uint32_t
            {
                Depth guard(*this);
                node = tree.unwrap_optional(node);
                if (!node)
                {
                    return base;
                }
                if (tree.get(node).symbol == "declarator-id")
                {
                    if (symbolic_name)
                    {
                        fail(Error::Conflict, "multiple declarator names");
                    }
                    symbolic_name = tree.simple_identifier(node);
                    return base;
                }
                auto ks = tree.kids(node);
                if (ks.empty())
                {
                    return base;
                }
                if (tree.get(ks[0]).symbol == "ptr-operator")
                {
                    auto ts = tree.tokens(ks[0], 16);
                    if (ts.empty())
                    {
                        fail(Error::Conflict, "empty dependent ptr operator");
                    }
                    auto spelling = tree.spelling(ts[0]);
                    auto op       = spelling == "*"    ? templates::Op::Pointer
                                    : spelling == "&"  ? templates::Op::LRef
                                    : spelling == "&&" ? templates::Op::RRef
                                                       : templates::Op::Count;
                    if (op == templates::Op::Count || ks.size() > 2)
                    {
                        fail(
                            Error::Unsupported,
                            "dependent pointer declarator"
                        );
                    }
                    auto d = allocate();
                    plan.code.push_back({.op = op, .dst = d, .a = base});
                    CV cv = CV::None;
                    for (std::size_t i = 1; i < ts.size(); ++i)
                    {
                        auto q = tree.spelling(ts[i]);
                        if (q == "const")
                        {
                            cv = merge(cv, CV::Const);
                        }
                        else if (q == "volatile")
                        {
                            cv = merge(cv, CV::Volatile);
                        }
                        else
                        {
                            fail(
                                Error::Unsupported,
                                "dependent pointer attribute"
                            );
                        }
                    }
                    if (cv != CV::None)
                    {
                        if (op != templates::Op::Pointer)
                        {
                            fail(Error::Type, "reference qualifiers");
                        }
                        auto r = allocate();
                        plan.code.push_back(
                            {.op        = templates::Op::Qualify,
                             .dst       = r,
                             .a         = d,
                             .immediate = unsigned(cv)}
                        );
                        d = r;
                    }
                    return self(self, ks.size() == 2 ? ks[1] : NodeId{}, d);
                }
                auto lb = std::ranges::find_if(
                    ks,
                    [&](auto x)
                    {
                        return tree.get(x).leaf()
                               && tree.get(x).token == Token::LeftBracket;
                    }
                );
                if (lb != ks.end())
                {
                    auto bound = tree.direct(node, "constant-expression");
                    if (!bound || tree.direct(node, "attribute-specifier-seq"))
                    {
                        fail(Error::Unsupported, "dependent array declarator");
                    }
                    auto slot = symbolic_value(bound);
                    auto d    = allocate();
                    plan.code.push_back(
                        {.op  = templates::Op::Array,
                         .dst = d,
                         .a   = base,
                         .b   = slot}
                    );
                    return self(self, lb == ks.begin() ? NodeId{} : ks[0], d);
                }
                if (ks.size() == 3 && tree.spelling(ks[0]) == "("
                    && tree.spelling(ks[2]) == ")")
                {
                    return self(self, ks[1], base);
                }
                if (ks.size() == 1)
                {
                    return self(self, ks[0], base);
                }
                fail(Error::Unsupported, "dependent declarator not lowered");
            };
            NodeId                          token{};
            RecordTemplate                  record_plan;
            std::optional<FunctionTemplate> function_plan;
            SymbolId                        specialized_primary{};
            std::vector<TypeId>             specialization_patterns;
            std::vector<NodeId>             specialization_slots;
            if (fn)
            {
                auto sp   = tree.direct(alias, "decl-specifier-seq"),
                     dn   = tree.direct(alias, "declarator"),
                     body = tree.direct(alias, "function-body");
                if (!sp || !dn || !body)
                {
                    fail(Error::Unsupported, "special function template");
                }
                auto tail_constraint = tree.direct(alias, "requires-clause");
                auto fn_attrs = tree.direct(alias, "attribute-specifier-seq");
                for (auto kid : tree.kids(alias))
                {
                    auto q = tree.unwrap_optional(kid);
                    if (q != sp && q != dn && q != body && q != tail_constraint && q != fn_attrs)
                    {
                        fail(
                            Error::Unsupported,
                            "attributed function template"
                        );
                    }
                }
                auto spec = specifiers(tree, sp, inner);
                auto fn_flags = attributes(tree, fn_attrs, AttrPosition::Function, inner);
                if (fn_flags.msabi)
                    fail(Error::Unsupported, "luna_msabi function template");
                spec.always_inline = fn_flags.always_inline;
                spec.prefer_constant |= fn_flags.comptime;
                if (files_.at(tree.get(n).span.file).active_consteval)
                {
                    spec.immediate = true;
                    spec.constant = false;
                }
                if (spec.automatic || spec.typedef_ || spec.external
                    || spec.static_ || spec.constinit_)
                {
                    fail(Error::Unsupported, "function template specifiers");
                }
                ParameterPackContext pack_context(*this, pack_entities);
                auto  dec = declarator(tree, dn, spec.type, inner);
                auto& sig = types_.get(dec.type);
                if (!dec.name_token || sig.kind != TypeKind::Function
                    || sig.variadic || types_.reference(sig.element)
                    || std::ranges::any_of(
                        sig.parameters,
                        [&](auto t)
                        {
                            return types_.reference(t);
                        }
                    ))
                {
                    fail(
                        Error::Unsupported,
                        "function template signature needs reference/pack "
                        "lowering"
                    );
                }
                token = dec.name_token;
                if (!scopes_.existing(inner, tree.identifier(token)).empty())
                {
                    fail(Error::Type, "function template shadows parameter");
                }
                // Emit canonical arguments first (including defaults), then the
                // substituted result and the declared parameter types. All
                // specialization work uses the existing colored FSM plan.
                if (plan.parameters.size() + dec.parameters.size() + 1
                    > opt_.templates.results)
                {
                    fail(Error::Budget, "function template result budget");
                }
                for (std::uint32_t i = 0; i < plan.parameters.size(); ++i)
                {
                    auto v = i;
                    if (plan.parameters[i].pack)
                    {
                        v = allocate();
                        plan.code.push_back(
                            {.op = templates::Op::PackSize, .dst = v, .a = i}
                        );
                    }
                    plan.code.push_back({.op = templates::Op::Emit, .a = v});
                }
                auto result = lower(lower, sig.element);
                plan.code.push_back({.op = templates::Op::Emit, .a = result});
                for (auto& p : dec.parameters)
                {
                    if (p.pack)
                    {
                        if (plan.parameters.empty()
                            || !plan.parameters.back().pack
                            || plan.parameters.back().kind
                                   != templates::ArgKind::Type
                            || types_.get(p.type).entity
                                   != parameter_sources.back().syntax)
                        {
                            fail(
                                Error::Unsupported,
                                "function parameter pack must expand terminal "
                                "type pack"
                            );
                        }
                    }
                    else
                    {
                        auto v = lower(lower, p.type);
                        plan.code.push_back(
                            {.op = templates::Op::Emit, .a = v}
                        );
                    }
                    if (p.name_token
                        && !scopes_
                                .existing(inner, tree.identifier(p.name_token))
                                .empty())
                    {
                        fail(
                            Error::Type,
                            "function parameter shadows template parameter"
                        );
                    }
                }
                function_plan = FunctionTemplate{
                    n,
                    alias,
                    body,
                    head_constraint,
                    tail_constraint,
                    scope,
                    spec,
                    std::move(dec),
                    parameter_sources,
                    slots
                };
            }
            else if (record)
            {
                record_plan.attributes = attributes(tree,
                    tree.direct(alias, "attribute-specifier-seq"), AttrPosition::Standalone, scope);
                record_plan.attributes.strict = files_.at(tree.get(n).span.file).active_consteval;
                auto class_head = tree.direct(record, "class-head");
                if (!class_head
                    || tree.direct(class_head, "attribute-specifier-seq")
                    || tree.direct(class_head, "base-clause")
                    || tree.direct(class_head, "class-property-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "class template with bases, attributes or properties"
                    );
                }
                auto name = tree.direct(class_head, "class-head-name");
                if (!name)
                {
                    fail(Error::Type, "class template name");
                }
                if (auto id = tree.direct(name, "simple-template-id"))
                {
                    auto template_name = tree.direct(id, "template-name");
                    if (!template_name || tree.kids(name).size() != 1)
                    {
                        fail(
                            Error::Unsupported,
                            "qualified class specialization"
                        );
                    }
                    token               = tree.simple_identifier(template_name);
                    specialized_primary = single_name(tree, token, scope);
                    auto family = record_families_.find(specialized_primary);
                    if (family == record_families_.end()
                        || !family->second.type_arity
                        || scopes_.get(specialized_primary).declaring_scope
                               != scope)
                    {
                        fail(
                            Error::Unsupported,
                            "class specialization primary must be a local "
                            "fixed-arity type template"
                        );
                    }
                    auto arguments = tree.direct(id, "template-argument-list");
                    if (!arguments)
                    {
                        fail(
                            Error::Unsupported,
                            "specialization requires explicit arguments"
                        );
                    }
                    reject_unlowered_expansion(tree, arguments);
                    auto as = tree.collect(
                        arguments,
                        "template-argument",
                        opt_.templates.arguments
                    );
                    if (as.size() != family->second.type_arity)
                    {
                        fail(
                            Error::Unsupported,
                            "class specialization arity (omitted defaults not "
                            "lowered)"
                        );
                    }
                    for (auto arg : as)
                    {
                        auto ty = tree.direct(arg, "type-id");
                        if (!ty)
                        {
                            fail(
                                Error::Unsupported,
                                "class specialization requires type patterns"
                            );
                        }
                        specialization_patterns.push_back(
                            type_id(tree, ty, inner)
                        );
                    }
                    if (explicit_specialization)
                    {
                        for (auto ty : specialization_patterns)
                        {
                            if (!closed_type(ty))
                            {
                                fail(
                                    Error::Type,
                                    "dependent explicit specialization"
                                );
                            }
                        }
                    }
                    else
                    {
                        for (auto& param : parameter_sources)
                        {
                            if (param.parameter.kind != templates::ArgKind::Type
                                || param.parameter.default_value
                                || param.parameter.pack)
                            {
                                fail(
                                    Error::Unsupported,
                                    "partial specialization requires fixed "
                                    "non-defaulted type parameters"
                                );
                            }
                            specialization_slots.push_back(param.syntax);
                        }
                        std::set<NodeId> deduced;
                        bool             distinct = false;
                        for (auto ty : specialization_patterns)
                        {
                            auto walk = ty;
                            for (std::size_t depth = 0;; ++depth)
                            {
                                if (depth >= opt_.depth)
                                {
                                    fail(
                                        Error::Budget,
                                        "partial specialization pattern depth"
                                    );
                                }
                                auto& t = types_.get(walk);
                                if (t.kind == TypeKind::Dependent)
                                {
                                    if (!slots.contains(t.entity))
                                    {
                                        fail(
                                            Error::Type,
                                            "undeduced partial specialization "
                                            "parameter"
                                        );
                                    }
                                    if (!deduced.insert(t.entity).second
                                        || t.cv != CV::None)
                                    {
                                        distinct = true;
                                    }
                                    break;
                                }
                                distinct = true;
                                if (closed_type(walk))
                                {
                                    break;
                                }
                                if (t.kind != TypeKind::Pointer
                                    && t.kind != TypeKind::LReference
                                    && t.kind != TypeKind::RReference)
                                {
                                    fail(
                                        Error::Unsupported,
                                        "partial specialization pattern "
                                        "outside fixed type subset"
                                    );
                                }
                                walk = t.element;
                            }
                        }
                        if (deduced.size() != specialization_slots.size())
                        {
                            fail(
                                Error::Type,
                                "undeduced partial specialization parameter"
                            );
                        }
                        if (!distinct)
                        {
                            fail(
                                Error::Type,
                                "partial specialization must be more "
                                "specialized than primary"
                            );
                        }
                    }
                    if (record_templates_.at(specialized_primary).is_union
                        != (tree.single_spelling(
                                tree.direct(class_head, "class-key")
                            )
                            == "union"))
                    {
                        fail(
                            Error::Type,
                            "incompatible specialization union key"
                        );
                    }
                }
                else
                {
                    if (explicit_specialization)
                    {
                        fail(
                            Error::Type,
                            "explicit class specialization requires template-id"
                        );
                    }
                    token = tree.simple_identifier(name);
                }
                if (!scopes_.existing(inner, tree.identifier(token)).empty())
                {
                    fail(
                        Error::Type,
                        "class template hides template parameter"
                    );
                }
                auto spelling =
                    tree.single_spelling(tree.direct(class_head, "class-key"));
                record_plan.is_union = spelling == "union";
                auto access =
                    spelling == "class" ? Access::Private : Access::Public;
                std::set<std::string> names;
                if (auto spec = tree.direct(record, "member-specification"))
                {
                    for (auto entry : tree.collect(
                             spec,
                             "member-entry",
                             opt_.max_region_nodes
                         ))
                    {
                        if (auto a = tree.direct(entry, "access-specifier"))
                        {
                            auto v = tree.single_spelling(a);
                            access = v == "public"      ? Access::Public
                                     : v == "protected" ? Access::Protected
                                                        : Access::Private;
                            continue;
                        }
                        auto member = tree.direct(entry, "member-declaration");
                        if (!member)
                        {
                            fail(
                                Error::Conflict,
                                "missing class template member"
                            );
                        }
                        auto sp = tree.direct(member, "decl-specifier-seq"),
                             ml = tree.direct(member, "member-declarator-list");
                        if (!sp || !ml
                            || tree.direct(member, "attribute-specifier-seq"))
                        {
                            fail(
                                Error::Unsupported,
                                "class template non-data member"
                            );
                        }
                        Spec specifier;
                        auto pack_index =
                            tree.collect(sp, "pack-index-specifier", 2);
                        if (pack_index.empty())
                        {
                            specifier = specifiers(tree, sp, inner);
                            if (specifier.automatic || specifier.constant
                                || specifier.immediate || specifier.constinit_
                                || specifier.typedef_ || specifier.external
                                || specifier.static_)
                            {
                                fail(
                                    Error::Unsupported,
                                    "class template member specifier"
                                );
                            }
                        }
                        else if (pack_slots.empty())
                        {
                            fail(
                                Error::Type,
                                "class member pack index without pack"
                            );
                        }
                        for (auto item : tree.collect(
                                 ml,
                                 "member-declarator",
                                 opt_.max_region_nodes
                             ))
                        {
                            auto dn = tree.direct(item, "declarator");
                            if (!dn || tree.kids(item).size() != 1)
                            {
                                fail(
                                    Error::Unsupported,
                                    "class template bitfield or initializer"
                                );
                            }
                            std::uint32_t member_slot;
                            NodeId        nt;
                            if (value_slots.empty() && pack_slots.empty())
                            {
                                auto d =
                                    declarator(tree, dn, specifier.type, inner);
                                if (types_.get(d.type).kind
                                    == TypeKind::Function)
                                {
                                    fail(
                                        Error::Unsupported,
                                        "class template member function"
                                    );
                                }
                                nt          = d.name_token;
                                member_slot = lower(lower, d.type);
                                publish_type(item, d.type);
                            }
                            else
                            {
                                symbolic_name = {};
                                member_slot   = symbolic(
                                    symbolic,
                                    dn,
                                    pack_index.empty()
                                        ? lower(lower, specifier.type)
                                        : symbolic_type(sp)
                                );
                                nt = symbolic_name;
                            }
                            if (!nt)
                            {
                                fail(
                                    Error::Type,
                                    "unnamed class template member"
                                );
                            }
                            auto member_name = tree.identifier(nt);
                            if (!names.insert(member_name).second
                                || !scopes_.existing(inner, member_name).empty()
                                || member_name == tree.identifier(token))
                            {
                                fail(
                                    Error::Type,
                                    "duplicate member or hidden template "
                                    "parameter"
                                );
                            }
                            if (record_plan.fields.size()
                                >= opt_.templates.results)
                            {
                                fail(
                                    Error::Budget,
                                    "class template member result budget"
                                );
                            }
                            record_plan.fields.push_back(
                                {std::move(member_name), {}, item, access}
                            );
                            plan.code.push_back(
                                {.op = templates::Op::Emit, .a = member_slot}
                            );
                        }
                    }
                }
            }
            else
            {
                std::uint32_t dst;
                if (value_slots.empty() && pack_slots.empty()
                    && template_slots.empty())
                {
                    auto result = type_id(tree, rhs, inner);
                    dst         = lower(lower, result);
                }
                else
                {
                    auto k = tree.kids(rhs);
                    if (k.empty() || k.size() > 2)
                    {
                        fail(
                            Error::Unsupported,
                            "dependent alias type-id shape"
                        );
                    }
                    dst = symbolic_type(k[0]);
                    if (k.size() == 2)
                    {
                        dst = symbolic(symbolic, k[1], dst);
                    }
                    if (symbolic_name)
                    {
                        fail(
                            Error::Conflict,
                            "name in abstract template type-id"
                        );
                    }
                    publish_type(rhs, types_.nominal(TypeKind::Dependent, rhs));
                }
                plan.code.push_back({.op = templates::Op::Emit, .a = dst});
                auto k = tree.kids(alias);
                if (k.size() < 4 || tree.get(k[1]).token != Token::Identifier)
                {
                    fail(Error::Unsupported, "alias template name");
                }
                token = k[1];
            }
            plan.code.push_back({.op = templates::Op::Complete});
            plan.slots = std::max(next, 1u);
            auto type_arity =
                std::ranges::all_of(
                    plan.parameters,
                    [](auto& p)
                    {
                        return p.kind == templates::ArgKind::Type && !p.pack;
                    }
                )
                    ? plan.parameters.size()
                    : 0;
            templates_.define(std::move(plan));
            scopes_.close(inner);
            if (specialized_primary)
            {
                register_record_specialization(
                    specialized_primary,
                    {n,
                     std::move(specialization_patterns),
                     std::move(specialization_slots),
                     std::move(record_plan)}
                );
                return;
            }
            if (function_plan)
            {
                auto previous = scopes_.existing(scope, tree.identifier(token));
                for (auto old : previous)
                {
                    if (!function_templates_.contains(old))
                    {
                        if (scopes_.get(old).kind == NameKind::Function)
                        {
                            continue;
                        }
                        fail(
                            Error::Unsupported,
                            "overload family outside unary constrained subset"
                        );
                    }
                    if (!unary_overload_pattern(*function_plan)
                        || !unary_overload_pattern(function_templates_.at(old)))
                    {
                        fail(
                            Error::Unsupported,
                            "overload family outside unary constrained subset"
                        );
                    }
                    auto& other   = function_templates_.at(old);
                    auto& old_sig = types_.get(other.pattern.type);
                    auto& new_sig = types_.get(function_plan->pattern.type);
                    auto& old_ret = types_.get(old_sig.element);
                    auto& new_ret = types_.get(new_sig.element);
                    if (old_sig.noexcept_ != new_sig.noexcept_
                        || ((old_ret.kind != TypeKind::Dependent
                             || new_ret.kind != TypeKind::Dependent)
                            && old_sig.element != new_sig.element))
                    {
                        fail(
                            Error::Unsupported,
                            "constrained overload result or exception "
                            "specification outside ranking subset"
                        );
                    }
                    if (!other.head_constraint && !other.tail_constraint
                        && !other.parameters[0].concept_constraint
                        && !function_plan->head_constraint
                        && !function_plan->tail_constraint
                        && !function_plan->parameters[0].concept_constraint)
                    {
                        fail(
                            Error::Unsupported,
                            "function template redeclaration needs equivalence "
                            "checking"
                        );
                    }
                }
            }
            Declaration declaration_info{
                tree.identifier(token),
                NameKind::Template,
                types_.nominal(TypeKind::Dependent, n),
                n,
                tree.get(n).span.file,
                tree.get(n).span.range.end()
            };
            declaration_info.function_template = bool(function_plan);
            auto sym = scopes_.declare(scope, std::move(declaration_info));
            register_template_entity(sym, tpl_entity);
            template_environments_.emplace(sym, scope.slot);
            if (!record && !function_plan && type_arity == 1)
            {
                unary_alias_templates_.insert(sym);
            }
            if (record)
            {
                record_templates_.emplace(sym, std::move(record_plan));
                record_families_.emplace(sym, RecordFamily{type_arity});
            }
            if (function_plan)
            {
                function_templates_.emplace(sym, std::move(*function_plan));
            }
        }
        catch (Failure const& e)
        {
            if (!scopes_.is_closed(inner))
            {
                scopes_.close(inner);
            }
            if (e.code() == Error::Unsupported || e.code() == Error::NonConstant
                || e.diag_code()
                       == static_cast<std::uint32_t>(
                           diagnostics::ErrorCode::
                               NameLookupDependentLookupFailure
                       ))
            {
                if (!concept_decl)
                {
                    register_ast_template(
                        tree,
                        n,
                        scope,
                        explicit_specialization
                    );
                    return;
                }
            }
            throw;
        }
    }

    ScopeId Session::materialize_merged_namespace(
        ScopeId    scope,
        SymbolId   existing_sym,
        NodeId     syntax,
        FileId     file,
        ByteOffset point
    )
    {
        auto& d         = scopes_.get(existing_sym);
        auto  merged_ns = scopes_.create(file, scope);
        namespace_scopes_.insert(merged_ns);
        scopes_.mark_namespace(merged_ns);
        auto merged_sym = scopes_.rebind_namespace(
            scope,
            existing_sym,
            {d.name,
             NameKind::Namespace,
             {},
             syntax ? syntax : d.syntax,
             file,
             point,
             merged_ns,
             d.exported}
        );
        publish(
            syntax ? syntax : d.syntax,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(merged_sym).syntax)
        );
        import_namespace_members(merged_ns, d.member_scope, point);
        return merged_ns;
    }

    void Session::import_namespace_members(
        ScopeId    dst_ns,
        ScopeId    src_ns,
        ByteOffset point
    )
    {
        if (dst_ns == src_ns)
        {
            return;
        }
        for (auto sym : scopes_.declarations(src_ns))
        {
            auto& decl = scopes_.get(sym);
            if (symbol_linkage(sym) == bmi::Linkage::Internal)
            {
                continue;
            }
            if (decl.file == scopes_.file_of(dst_ns))
            {
                continue;
            }
            import_module_symbol(dst_ns, sym, point);
        }
    }

    void Session::import_module_symbol(
        ScopeId    scope,
        SymbolId   sym,
        ByteOffset point
    )
    {
        auto& d = scopes_.get(sym);
        if (d.kind != NameKind::Namespace || !d.member_scope)
        {
            scopes_.import_symbol(scope, sym, point);
            return;
        }
        auto target_file = scopes_.file_of(scope);
        auto existing    = scopes_.existing(scope, d.name);
        if (existing.empty())
        {
            scopes_.import_symbol(scope, sym, point);
            return;
        }
        if (existing.size() != 1)
        {
            fail(
                Error::Type,
                "imported symbol conflicts with existing declaration"
            );
        }
        auto old_sym = existing[0];
        if (old_sym == sym)
        {
            return;
        }
        auto& prev       = scopes_.get(old_sym);
        auto  is_std_mod = [](std::string_view m)
        {
            return m == "std" || m.starts_with("std.");
        };
        bool mod_merge = (files_.contains(d.file)
                          && is_std_mod(files_.at(d.file).module.name))
                         || (files_.contains(target_file)
                             && is_std_mod(files_.at(target_file).module.name))
                         || d.member_scope == native_std_scope_
                         || native_meta_scopes_.contains(d.member_scope);
        if (prev.kind != NameKind::Namespace || !prev.member_scope
            || namespace_aliases_.contains(old_sym)
            || (!mod_merge && native_meta_scopes_.contains(prev.member_scope)))
        {
            fail(
                Error::Type,
                "imported symbol conflicts with existing declaration"
            );
        }
        ScopeId dst_ns = prev.member_scope;
        if (prev.file != target_file || scopes_.is_closed(dst_ns))
        {
            dst_ns = materialize_merged_namespace(
                scope,
                old_sym,
                d.syntax,
                target_file,
                point
            );
        }
        import_namespace_members(dst_ns, d.member_scope, point);
    }

    ScopeId Session::open_namespace(
        Tree&   tree,
        NodeId  token,
        ScopeId parent,
        NodeId  syntax
    )
    {
        auto name     = tree.identifier(token);
        auto file     = tree.get(token).span.file;
        auto previous = scopes_.existing(parent, name);
        if (!previous.empty())
        {
            if (previous.size() != 1)
            {
                fail(Error::Type, "ambiguous namespace definition");
            }
            auto& d = scopes_.get(previous[0]);
            if (d.kind != NameKind::Namespace || !d.member_scope
                || namespace_aliases_.contains(previous[0])
                || native_meta_scopes_.contains(d.member_scope))
            {
                fail(
                    Error::Type,
                    "namespace definition conflicts with existing name"
                );
            }
            if (d.file != file || scopes_.is_closed(d.member_scope))
            {
                auto merged_ns = materialize_merged_namespace(
                    parent,
                    previous[0],
                    syntax,
                    file,
                    tree.get(token).span.range.end()
                );
                publish(
                    token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(
                        scopes_.get(scopes_.existing(parent, name)[0]).syntax
                    )
                );
                return merged_ns;
            }
            publish(
                token,
                st::Field(st::Facet::Binding),
                st::Value::node(d.syntax)
            );
            return d.member_scope;
        }
        auto ns = scopes_.create(file, parent);
        namespace_scopes_.insert(ns);
        scopes_.mark_namespace(ns);
        auto id = scopes_.declare(
            parent,
            {name,
             NameKind::Namespace,
             {},
             syntax,
             file,
             tree.get(token).span.range.end(),
             ns}
        );
        publish(
            token,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(id).syntax)
        );
        return ns;
    }

    void Session::namespace_definition(Tree& tree, NodeId n, ScopeId scope)
    {
        auto k = tree.kids(n);
        if (k.size() != 1)
        {
            fail(Error::Conflict, "namespace wrapper");
        }
        auto definition = k.front();
        auto kind       = tree.get(definition).symbol;
        if (kind != "named-namespace-definition"
            && kind != "nested-namespace-definition"
            && kind != "unnamed-namespace-definition")
        {
            fail(Error::Unsupported, "unknown namespace definition");
        }
        auto children = tree.kids(definition);
        auto start    = std::ranges::find_if(
            children,
            [&](auto c)
            {
                return tree.get(c).leaf()
                       && tree.get(c).token == Token::LeftBrace;
            }
        );
        if (start == children.end())
        {
            fail(Error::Conflict, "namespace braces");
        }
        std::vector<NodeId> names;
        for (auto i = children.begin(); i != start; ++i)
        {
            auto ts = tree.tokens(*i, 256);
            for (auto t : ts)
            {
                auto tok = tree.get(t).token;
                if (tok == Token::Identifier)
                {
                    names.push_back(t);
                }
                else if (
                    tok != Token::KwNamespace && tok != Token::ScopeResolution
                )
                {
                    fail(
                        Error::Unsupported,
                        "inline namespace or namespace attribute"
                    );
                }
            }
        }
        if (kind == "unnamed-namespace-definition")
        {
            if (!names.empty())
            {
                fail(Error::Conflict, "unnamed namespace name");
            }
            auto i = unnamed_namespaces_.find(scope);
            if (i == unnamed_namespaces_.end())
            {
                auto ns = scopes_.create(tree.get(definition).span.file, scope);
                namespace_scopes_.insert(ns);
                scopes_.mark_namespace(ns);
                scopes_.using_namespace(
                    scope,
                    ns,
                    tree.get(*start).span.range.end()
                );
                i = unnamed_namespaces_.emplace(scope, ns).first;
            }
            scope = i->second;
        }
        else
        {
            if (names.empty()
                || (kind == "named-namespace-definition" && names.size() != 1))
            {
                fail(Error::Conflict, "namespace name");
            }
            for (auto token : names)
            {
                scope = open_namespace(tree, token, scope, definition);
            }
        }
        if (auto nsbody = tree.direct(definition, "namespace-body"))
        {
            if (auto seq = tree.direct(nsbody, "declaration-seq"))
            {
                analyze_declaration(tree, seq, scope);
            }
        }
        scopes_.advance_chain(scope, tree.get(definition).span.range.end());
    }

    void Session::namespace_alias(Tree& tree, NodeId n, ScopeId scope)
    {
        auto k         = tree.kids(n);
        auto qualified = tree.direct(n, "qualified-namespace-specifier"),
             part      = tree.direct(n, "splice-specifier");
        if ((!qualified && !part) || k.size() != 5
            || tree.get(k[1]).token != Token::Identifier)
        {
            fail(Error::Unsupported, "namespace alias shape");
        }
        SymbolId existing{};
        if (part)
        {
            auto r = splice(tree, part, scope);
            if (r.kind != ReflectKind::Entity || !r.symbol)
            {
                fail(
                    Error::Type,
                    "namespace alias splice must name a namespace"
                );
            }
            existing  = r.symbol;
            qualified = part;
        }
        else
        {
            existing = unique_syntax(tree, qualified, scope);
        }
        auto& d = scopes_.get(existing);
        if (d.kind != NameKind::Namespace || !d.member_scope)
        {
            fail(Error::Type, "namespace alias target is not a namespace");
        }
        auto id = scopes_.declare(
            scope,
            {tree.identifier(k[1]),
             NameKind::Namespace,
             {},
             n,
             tree.get(n).span.file,
             tree.get(n).span.range.end(),
             d.member_scope}
        );
        namespace_aliases_.insert(id);
        auto target = namespace_alias_targets_.find(existing);
        namespace_alias_targets_.emplace(
            id,
            target == namespace_alias_targets_.end() ? existing : target->second
        );
        publish(
            qualified,
            st::Field(st::Facet::Binding),
            st::Value::node(d.syntax)
        );
    }

    Session::Nominal Session::new_nominal(
        Tree&    tree,
        NodeId   syntax,
        NodeId   token,
        ScopeId  scope,
        TypeKind kind,
        TypeId   underlying,
        bool     scoped
    )
    {
        if (token)
        {
            auto existing = scopes_.existing(scope, tree.identifier(token));
            if (!existing.empty())
            {
                if (existing.size() != 1)
                {
                    fail(Error::Type, "nominal name conflict");
                }
                auto& d = scopes_.get(existing[0]);
                if (d.kind != NameKind::Type || !d.member_scope
                    || d.declaring_scope != scope)
                {
                    fail(
                        Error::Unsupported,
                        "tag and ordinary name collision or alias redeclaration"
                    );
                }
                auto& t = types_.get(d.type);
                if (t.kind != kind || t.element != underlying
                    || t.scoped_enum != scoped)
                {
                    fail(Error::Type, "incompatible nominal redeclaration");
                }
                publish(
                    token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(d.syntax)
                );
                publish_type(token, d.type);
                return {d.type, d.member_scope};
            }
        }
        auto entity  = annotation_node(syntax);
        auto type    = types_.nominal(kind, entity, underlying, scoped);
        auto members = scopes_.create(tree.get(syntax).span.file, scope);
        nominal_scopes_.emplace(entity, members);
        if (token)
        {
            auto decl_pt = tree.get(token).span.range.end();
            if (kind == TypeKind::Enum)
            {
                auto eh = tree.direct(syntax, "enum-head");
                auto eb = eh ? tree.direct(eh, "enum-base")
                             : tree.direct(syntax, "enum-base");
                if (eb)
                {
                    decl_pt = std::max(decl_pt, tree.get(eb).span.range.end());
                }
            }
            auto id = scopes_.declare(
                scope,
                {tree.identifier(token),
                 NameKind::Type,
                 type,
                 entity,
                 tree.get(syntax).span.file,
                 decl_pt,
                 members}
            );
            publish(
                token,
                st::Field(st::Facet::Binding),
                st::Value::node(scopes_.get(id).syntax)
            );
            publish_type(token, type);
        }
        return {type, members};
    }

    TypeId Session::elaborated(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    standalone
    )
    {
        auto ts = tree.tokens(n, 256);
        if (ts.size() != 2 || tree.get(ts[1]).token != Token::Identifier)
        {
            fail(Error::Unsupported, "qualified elaborated type or attributes");
        }
        auto key = tree.spelling(ts[0]);
        if (key != "struct" && key != "class" && key != "union"
            && key != "enum")
        {
            fail(Error::Type, "unknown elaborated type key");
        }
        auto name = tree.identifier(ts[1]);
        auto kind = key == "enum" ? TypeKind::Enum : TypeKind::Record;
        if (!standalone)
        {
            auto r = lookup(scope, name, tree.get(ts[1]).span.range.begin);
            if (r.status == Status::Valid)
            {
                if (r.symbols.size() != 1)
                {
                    fail(Error::Type, "ambiguous elaborated name");
                }
                auto& d = scopes_.get(r.symbols[0]);
                if (d.kind != NameKind::Type || types_.get(d.type).kind != kind
                    || !d.member_scope)
                {
                    fail(Error::Unsupported, "elaborated type name hiding");
                }
                if (kind == TypeKind::Record)
                {
                    auto k = record_keys_.find(types_.get(d.type).entity);
                    if (k != record_keys_.end()
                        && k->second != (key == "union"))
                    {
                        fail(Error::Type, "incompatible union/class key");
                    }
                }
                publish_type(n, d.type);
                publish(
                    ts[1],
                    st::Field(st::Facet::Binding),
                    st::Value::node(d.syntax)
                );
                return d.type;
            }
            if (r.status != Status::Invalid)
            {
                require(r.status);
            }
        }
        if (kind == TypeKind::Enum)
        {
            fail(
                Error::Unsupported,
                "enum forward declaration requires enum-base/scoped enum syntax"
            );
        }
        auto out        = new_nominal(tree, n, ts[1], scope, kind);
        auto [i, added] = record_keys_.try_emplace(
            types_.get(out.type).entity,
            key == "union"
        );
        if (i->second != (key == "union"))
        {
            fail(Error::Type, "incompatible union/class key");
        }
        publish_type(n, out.type);
        return out.type;
    }

    Session::SpecialSource Session::special_source(
        Tree&            tree,
        NodeId           n,
        std::string_view class_name,
        Access           access,
        ScopeId          scope
    )
    {
        auto dec  = tree.direct(n, "declarator"),
             body = tree.direct(n, "function-body");
        if (!dec || !body || tree.direct(n, "function-contract-specifier-seq"))
        {
            fail(
                Error::Unsupported,
                "special member requires inline ordinary compound body"
            );
        }
        auto form = SpecialBody::Compound;
        if (!tree.direct(body, "compound-statement"))
        {
            if (tree.direct(body, "deleted-function-body"))
            {
                form = SpecialBody::Deleted;
            }
            else
            {
                auto ts = tree.tokens(body, 4);
                if (ts.size() == 3 && tree.get(ts[1]).token == Token::KwDefault)
                {
                    form = SpecialBody::Defaulted;
                }
                else
                {
                    fail(Error::Unsupported, "unsupported special member body");
                }
            }
        }
        bool constant = false, explicit_ = false, is_virtual = false;
        std::vector<ByteRange> s_attr_ranges;
        std::vector<ByteRange> s_explicit_ranges;
        for (auto attr :
             tree.collect(n, "attribute-specifier-seq", opt_.max_region_nodes))
        {
            s_attr_ranges.push_back(tree.get(attr).span.range);
        }
        auto s_explicit_nodes =
            tree.collect(n, "explicit-specifier", opt_.max_region_nodes);
        for (auto ex : s_explicit_nodes)
        {
            if (tree.get(ex).span.range.begin
                < tree.get(dec).span.range.begin)
            {
                s_explicit_ranges.push_back(tree.get(ex).span.range);
                if (auto cond = tree.direct(ex, "constant-expression"))
                {
                    if (scope)
                    {
                        explicit_ =
                            explicit_ || satisfies_constraint(tree, cond, scope);
                    }
                    else
                    {
                        explicit_ = true;
                    }
                }
                else
                {
                    explicit_ = true;
                }
            }
        }
        auto in_s_attr = [&](ByteRange r)
        {
            return std::ranges::any_of(
                s_attr_ranges,
                [&](ByteRange a)
                {
                    return r.begin >= a.begin && r.end() <= a.end();
                }
            );
        };
        auto in_s_explicit = [&](ByteRange r)
        {
            return std::ranges::any_of(
                s_explicit_ranges,
                [&](ByteRange a)
                {
                    return r.begin >= a.begin && r.end() <= a.end();
                }
            );
        };
        for (auto token : tree.tokens(n, opt_.max_region_nodes))
        {
            if (tree.get(token).span.range.begin
                >= tree.get(dec).span.range.begin)
            {
                break;
            }
            if (in_s_attr(tree.get(token).span.range)
                || in_s_explicit(tree.get(token).span.range))
            {
                continue;
            }
            auto k = tree.get(token).token;
            if (k == Token::KwConstexpr)
            {
                constant = true;
            }
            else if (k == Token::KwExplicit)
            {
                explicit_ = true;
            }
            else if (k == Token::KwVirtual)
            {
                is_virtual = true;
            }
            else if (k != Token::KwInline)
            {
                fail(
                    Error::Unsupported,
                    "special member specifier or ordinary member function"
                );
            }
        }
        auto names = tree.collect(dec, "declarator-id", opt_.max_region_nodes);
        if (names.empty())
        {
            fail(Error::Unsupported, "missing special member name");
        }
        auto ts   = tree.tokens(names.front(), 3);
        bool dtor = ts.size() == 2 && tree.spelling(ts.front()) == "~";
        if (ts.size() != 1 + std::size_t(dtor)
            || tree.get(ts.back()).token != Token::Identifier
            || tree.identifier(ts.back()) != class_name)
        {
            fail(
                Error::Unsupported,
                "ordinary member function requires this-object overload rules"
            );
        }
        if (auto vs = tree.direct(n, "virt-specifier-seq"))
        {
            if (!dtor)
            {
                fail(Error::Type, "constructor cannot have virtual specifier");
            }
            bool ov = false, fin = false;
            for (auto t : tree.tokens(vs, 4))
            {
                auto v = tree.spelling(t);
                if (v == "override" && !ov)
                {
                    ov = true;
                }
                else if (v == "final" && !fin)
                {
                    fin = true;
                }
                else
                {
                    fail(Error::Type, "invalid virtual specifier");
                }
            }
            is_virtual = true;
        }
        if (dtor && explicit_)
        {
            fail(Error::Type, "explicit destructor");
        }
        return {
            n,
            dec,
            body,
            ts.back(),
            access,
            dtor,
            constant,
            form,
            explicit_,
            is_virtual
        };
    }

    void Session::register_special(
        Tree&          tree,
        SpecialSource& src,
        TypeId         type,
        ScopeId        members
    )
    {
        auto* r = types_.record(type);
        if (!r)
        {
            fail(Error::Unsupported, "special member on incomplete record");
        }
        auto old         = destructor_name_;
        destructor_name_ = src.destructor ? src.name : NodeId{};
        Decl dec;
        try
        {
            dec = declarator(
                tree,
                src.dec,
                types_.builtin(Builtin::Void),
                members,
                false,
                false,
                true
            );
        }
        catch (...)
        {
            destructor_name_ = old;
            throw;
        }
        destructor_name_ = old;
        auto& sig        = types_.get(dec.type);
        if (dec.name_token != src.name || sig.kind != TypeKind::Function
            || sig.variadic || sig.parameters.size() != dec.parameters.size()
            || (src.destructor && !sig.parameters.empty()))
        {
            fail(Error::Type, "invalid special member signature");
        }
        bool copy = false, move = false;
        if (!src.destructor && sig.parameters.size() == 1
            && types_.reference(sig.parameters.front()))
        {
            auto& ref  = types_.get(sig.parameters.front());
            auto  base = ref.element;
            if (types_.unqualify(base) == type
                && !contains(types_.get(base).cv, CV::Volatile))
            {
                copy = ref.kind == TypeKind::LReference;
                move = ref.kind == TypeKind::RReference
                       && types_.get(base).cv == CV::None;
            }
        }
        auto& ops = record_operations_[types_.get(type).entity];
        if (src.destructor ? bool(ops.destructor)
                           : std::ranges::any_of(
                                 ops.constructors,
                                 [&](auto& c)
                                 {
                                     return types_.get(c.signature).parameters
                                            == sig.parameters;
                                 }
                             ))
        {
            fail(Error::Type, "duplicate special member");
        }
        if (functions_.size() >= opt_.max_functions)
        {
            fail(Error::Budget, "special member function budget");
        }
        auto function = std::uint32_t(functions_.size());
        bool has_vbase_in_charge =
            !src.destructor && !r->is_union && !r->virtual_bases.empty();
        auto sp_arity = std::uint32_t(
            1 + (r->is_union ? 0 : r->bases.size() + r->members.size())
            + (has_vbase_in_charge ? 1u : 0u) + sig.parameters.size()
        );
        functions_.push_back(
            {std::max<std::uint32_t>(1, sp_arity),
             sp_arity,
             false,
             {{.op = vm::Op::NonConstant}}}
        );
        if (src.form == SpecialBody::Defaulted && !sig.parameters.empty()
            && !copy && !move)
        {
            fail(
                Error::Type,
                "only special member functions can be explicitly defaulted"
            );
        }
        bool implicit_delete =
            src.form == SpecialBody::Defaulted && !src.destructor && !copy
            && !move
            && std::ranges::any_of(
                r->members,
                [&](auto& m)
                {
                    return contains(types_.get(m.type).cv, CV::Const)
                           && !default_members_.contains(m.syntax)
                           && !default_float_members_.contains(m.syntax)
                           && !default_expr_members_.contains(m.syntax)
                           && !zero_default_members_.contains(m.syntax);
                }
            );
        if (std::ranges::any_of(
                dec.parameters,
                [](Param const& p)
                {
                    return bool(p.default_expr);
                }
            ))
        {
            std::vector<std::pair<NodeId, ScopeId>> defs;
            for (auto& p : dec.parameters)
            {
                defs.emplace_back(p.default_expr, members);
            }
            ctor_default_exprs_[function] = std::move(defs);
        }
        bool          is_virt_dtor  = false;
        std::uint32_t dtor_dispatch = vm::invalid;
        if (src.destructor && r->traits.polymorphic)
        {
            is_virt_dtor = src.is_virtual;
            if (!is_virt_dtor)
            {
                walk_bases(
                    type,
                    [&](TypeId bt, std::span<std::uint32_t const>)
                    {
                        if (auto oit =
                                record_operations_.find(types_.get(bt).entity);
                            oit != record_operations_.end()
                            && oit->second.destructor
                            && oit->second.destructor->is_virtual)
                        {
                            is_virt_dtor = true;
                        }
                    }
                );
            }
            if (is_virt_dtor)
            {
                if (functions_.size() >= opt_.max_functions)
                {
                    fail(Error::Budget, "virtual destructor thunk budget");
                }
                dtor_dispatch = std::uint32_t(functions_.size());
                functions_.push_back(
                    {1, 1, true, {{.op = vm::Op::Unsupported}}}
                );
                function_params_[dtor_dispatch] = {types_.pointer(type)};
                function_returns_[dtor_dispatch] =
                    types_.builtin(Builtin::Void);
                virtual_dispatch_dirty_ = true;
            }
        }
        SpecialMember info{
            dec.type,
            function,
            src.access,
            src.syntax,
            src.form,
            implicit_delete,
            copy,
            move,
            src.explicit_,
            src.constant,
            is_virt_dtor,
            dtor_dispatch
        };
        if (src.destructor)
        {
            ops.destructor = info;
        }
        else
        {
            ops.constructors.push_back(info);
        }
        src.declaration = std::move(dec);
        src.function    = function;
    }

    void Session::compile_special(
        Tree&                tree,
        SpecialSource const& src,
        TypeId               type,
        ScopeId              members
    )
    {
        auto* r        = types_.record(type);
        auto& dec      = src.declaration;
        auto& sig      = types_.get(dec.type);
        auto  function = src.function;
        auto& ops      = record_operations_.at(types_.get(type).entity);
        auto& info     = src.destructor ? *ops.destructor
                                        : *std::ranges::find_if(
                                              ops.constructors,
                                              [&](auto& c)
                                              {
                                              return c.function == function;
                                              }
                                          );
        if (!src.body || info.deleted()
            || ((info.copy || info.move) && info.body != SpecialBody::Compound
                && r->virtual_bases.empty()))
        {
            publish_type(src.syntax, dec.type);
            publish_type(src.name, dec.type);
            publish(
                src.name,
                st::Field(st::Facet::Binding),
                st::Value::node(src.syntax)
            );
            return;
        }
        auto scope = scopes_.create(tree.get(src.syntax).span.file, members);
        PackBindings enclosing_packs(*this);
        bind_enclosing_packs(members, enclosing_packs);
        DiagFrameGuard diag_special(
            *this,
            to_diag_span(tree, src.syntax),
            src.destructor ? "in destructor" : "in constructor"
        );
        Builder b(opt_.lowering);
        b.runtime_body = !comptime_type(type);
        b.this_object                    = b.object(type);
        b.objects[b.this_object].address = b.reg();
        b.object_scopes.emplace_back();
        std::vector<std::uint32_t> base_regs, field_regs, param_regs;
        bool                       has_vbase_in_charge =
            !src.destructor && !r->is_union && !r->virtual_bases.empty();
        std::uint32_t in_charge_reg = vm::invalid;
        if (!r->is_union)
        {
            for (auto& bs : r->bases)
            {
                (void)bs;
                base_regs.push_back(b.reg());
            }
            for (auto& m : r->members)
            {
                (void)m;
                field_regs.push_back(b.reg());
            }
            if (has_vbase_in_charge)
            {
                in_charge_reg = b.reg();
            }
        }
        for (std::size_t i = 0; i < dec.parameters.size(); ++i)
        {
            param_regs.push_back(b.reg());
        }
        b.parameters = std::uint32_t(
            1 + base_regs.size() + field_regs.size()
            + (has_vbase_in_charge ? 1u : 0u) + param_regs.size()
        );
        std::vector<std::uint32_t> base_objs, fields;
        if (!r->is_union)
        {
            for (std::size_t bi = 0; bi < r->bases.size(); ++bi)
            {
                auto id = project_object(b, r->bases[bi].type, base_regs[bi]);
                b.objects[id].is_base_subobject = true;
                base_objs.push_back(id);
                b.objects[b.this_object].children.push_back(id);
            }
            auto owner_members =
                nominal_scopes_.contains(types_.get(type).entity)
                    ? nominal_scopes_.at(types_.get(type).entity)
                    : members;
            for (std::size_t mi = 0; mi < r->members.size(); ++mi)
            {
                auto& m    = r->members[mi];
                auto  id   = project_object(b, m.type, field_regs[mi]);
                auto  syms = scopes_.existing(owner_members, m.name);
                if (syms.size() == 1)
                {
                    b.member_objects.emplace(syms.front(), id);
                }
                fields.push_back(id);
                b.objects[b.this_object].children.push_back(id);
            }
        }
        for (std::size_t i = 0; i < dec.parameters.size(); ++i)
        {
            auto p   = dec.parameters[i];
            auto reg = param_regs[i];
            if (!p.name_token)
            {
                continue;
            }
            auto t =
                types_.reference(p.type)
                    ? p.type
                    : types_.qualify(sig.parameters[i], types_.get(p.type).cv);
            auto id = scopes_.declare(
                scope,
                {tree.identifier(p.name_token),
                 NameKind::Variable,
                 t,
                 p.syntax,
                 tree.get(p.syntax).span.file,
                 tree.get(p.name_token).span.range.end()}
            );
            if (types_.reference(t))
            {
                auto referent = types_.get(t).element;
                if (types_.record(referent))
                {
                    b.record_locals.emplace(
                        id,
                        project_object(b, referent, reg)
                    );
                }
                else
                {
                    b.reference_locals.emplace(id, reg);
                }
            }
            else if (types_.record(t))
            {
                b.record_locals.emplace(id, project_object(b, t, reg));
            }
            else if (
                types_.arithmetic(t) || types_.get(t).kind == TypeKind::Pointer
                || types_.get(t).kind == TypeKind::Enum
            )
            {
                auto object  = allocate_object(b, t);
                auto address = b.objects.at(object).address;
                b.emit(
                    {.op  = vm::Op::Store,
                     .a   = address,
                     .b   = reg,
                     .aux = contains(types_.get(t).cv, CV::Volatile) ? 1u : 0u}
                );
                b.reference_locals.emplace(id, address);
                b.object_scopes.back().emplace_back(address);
            }
            else
            {
                b.locals.emplace(id, reg);
            }
            publish_type(p.syntax, t);
            publish_type(p.name_token, t);
        }
        RuntimePackGuard special_runtime_guard{*this};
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
                auto tok    = tree.get(p.name_token);
                auto pname  = tree.identifier(p.name_token);
                pack_symbol = scopes_.declare(
                    scope,
                    {std::move(pname),
                     NameKind::Variable,
                     p.type,
                     annotation_node(p.syntax),
                     tok.span.file,
                     tok.span.range.end()}
                );
                special_runtime_guard.id = pack_symbol;
            }
            RuntimePack pack{
                &b,
                std::uint32_t(
                    offset < param_regs.size() ? param_regs[offset] : 0
                ),
                {}
            };
            for (std::size_t i = offset; i < dec.parameters.size(); ++i)
            {
                auto declared =
                    types_.reference(dec.parameters[i].type)
                        ? dec.parameters[i].type
                        : types_.qualify(
                              sig.parameters[i],
                              types_.get(dec.parameters[i].type).cv
                          );
                auto base = types_.remove_reference(declared);
                pack.types.push_back(base);
                auto preg = param_regs[i];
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
            }
            if (pack_symbol)
            {
                runtime_packs_.emplace(pack_symbol, std::move(pack));
            }
        }
        {
            std::vector<TypeId> ps{types_.pointer(type)};
            if (!r->is_union)
            {
                for (auto& bs : r->bases)
                {
                    ps.push_back(types_.pointer(bs.type));
                }
                for (auto& m : r->members)
                {
                    auto mt = m.type;
                    while (types_.get(mt).kind == TypeKind::Array)
                    {
                        mt = types_.get(mt).element;
                    }
                    if (types_.reference(mt))
                    {
                        mt = types_.pointer(types_.get(mt).element);
                    }
                    ps.push_back(types_.pointer(mt));
                }
                if (has_vbase_in_charge)
                {
                    ps.push_back(types_.builtin(Builtin::Int));
                }
            }
            for (auto p : sig.parameters)
            {
                ps.push_back(
                    types_.get(p).kind == TypeKind::Record ? types_.pointer(p)
                                                           : p
                );
            }
            function_params_[function] = std::move(ps);
        }
        if (src.destructor || sig.noexcept_)
        {
            b.emit({.op = vm::Op::NoexceptBoundary});
        }
        auto ci = tree.direct(src.body, "ctor-initializer");
        if (src.destructor && ci)
        {
            fail(Error::Type, "destructor initializer list");
        }
        if (!src.destructor)
        {
            struct PackBaseInit
            {
                NodeId                item;
                std::vector<SymbolId> packs;
                std::size_t           index;
            };
            std::map<std::string, Init> inits;
            std::map<std::size_t, Init> base_inits;
            std::map<std::size_t, Init> vbase_inits;
            std::map<std::size_t, PackBaseInit> base_pack_inits;
            std::map<std::size_t, PackBaseInit> vbase_pack_inits;
            std::map<std::size_t, std::pair<std::size_t, Init>>
                 anon_union_inits;
            bool delegated = false;
            if ((info.copy || info.move) && info.body != SpecialBody::Compound
                && !dec.parameters.empty() && dec.parameters[0].name_token)
            {
                auto p0_sym = scopes_.existing(
                    scope,
                    tree.identifier(dec.parameters[0].name_token)
                );
                if (!p0_sym.empty())
                {
                    auto src_obj_it = b.record_locals.find(p0_sym.front());
                    if (src_obj_it != b.record_locals.end())
                    {
                        auto src_obj = src_obj_it->second;
                        auto find_vbase_obj =
                            [&](std::uint32_t root_obj, TypeId vt)
                        {
                            auto anchor = types_.unqualify(vt);
                            std::optional<SubobjectPath> vpath;
                            walk_bases(
                                type,
                                [&](TypeId                         cand,
                                    std::span<std::uint32_t const> route)
                                {
                                    if (!vpath
                                        && types_.unqualify(cand) == anchor)
                                    {
                                        vpath = SubobjectPath(
                                            route.begin(),
                                            route.end()
                                        );
                                    }
                                }
                            );
                            if (!vpath)
                            {
                                fail(
                                    Error::Conflict,
                                    "missing virtual base path"
                                );
                            }
                            auto cur = root_obj;
                            for (auto slot : *vpath)
                            {
                                cur = b.objects.at(cur).children.at(slot);
                            }
                            return cur;
                        };
                        if (has_vbase_in_charge)
                        {
                            auto br = b.emit(
                                {.op = vm::Op::Branch, .a = in_charge_reg}
                            );
                            b.code[br].b = b.pc();
                            for (auto vt : r->virtual_bases)
                            {
                                auto dst_v = find_vbase_obj(b.this_object, vt);
                                auto src_v = find_vbase_obj(src_obj, vt);
                                b.objects[dst_v].is_base_subobject = true;
                                copy_initialize_aggregate(
                                    b,
                                    dst_v,
                                    src_v,
                                    false
                                );
                            }
                            b.code[br].aux = b.pc();
                        }
                        for (std::size_t bi = 0; bi < r->bases.size(); ++bi)
                        {
                            if (r->bases[bi].is_virtual)
                            {
                                continue;
                            }
                            copy_initialize_aggregate(
                                b,
                                base_objs[bi],
                                b.objects.at(src_obj).children.at(bi),
                                false
                            );
                        }
                        for (std::size_t mi = 0; mi < fields.size(); ++mi)
                        {
                            copy_initialize_aggregate(
                                b,
                                fields[mi],
                                b.objects.at(src_obj).children.at(
                                    r->bases.size() + mi
                                ),
                                false
                            );
                        }
                        delegated = true;
                    }
                }
            }
            if (ci)
            {
                auto list      = tree.direct(ci, "mem-initializer-list");
                auto list_toks = tree.tokens(list, opt_.max_region_nodes);
                auto file      = tree.get(src.syntax).span.file;
                for (auto item : tree.collect(
                         list,
                         "mem-initializer",
                         opt_.max_region_nodes
                     ))
                {
                    auto item_end = tree.get(item).span.range.end();
                    auto next_tk  = std::ranges::find_if(
                        list_toks,
                        [&](NodeId tk)
                        {
                            return tree.get(tk).span.range.begin >= item_end;
                        }
                    );
                    bool item_is_pack =
                        (next_tk != list_toks.end()
                         && tree.get(*next_tk).token == Token::Ellipsis);
                    if (item_is_pack)
                    {
                        auto                  key = tree.direct(item, "mem-initializer-id");
                        auto                  cod = key ? tree.direct(key, "class-or-decltype") : NodeId{};
                        std::vector<SymbolId> ipacks;
                        std::set<SymbolId>    iseen;
                        auto its = tree.tokens(item, opt_.max_region_nodes);
                        for (std::size_t ti = 0; ti < its.size(); ++ti)
                        {
                            if (tree.get(its[ti]).token != Token::Identifier)
                            {
                                continue;
                            }
                            if (ti >= 3 && tree.spelling(its[ti - 3]) == "sizeof"
                                && tree.get(its[ti - 2]).token == Token::Ellipsis
                                && tree.spelling(its[ti - 1]) == "(")
                            {
                                continue;
                            }
                            if (ti + 2 < its.size()
                                && tree.get(its[ti + 1]).token == Token::Ellipsis
                                && tree.spelling(its[ti + 2]) == "[")
                            {
                                continue;
                            }
                            auto r_lk = lookup(
                                scope,
                                tree.identifier(its[ti]),
                                tree.get(its[ti]).span.range.begin
                            );
                            if (r_lk.status == Status::Valid
                                && r_lk.symbols.size() == 1)
                            {
                                auto sym = r_lk.symbols.front();
                                if ((active_packs_.contains(sym)
                                     || runtime_packs_.contains(sym)
                                     || global_packs_.contains(sym))
                                    && iseen.insert(sym).second)
                                {
                                    ipacks.push_back(sym);
                                }
                            }
                        }
                        if (ipacks.empty())
                        {
                            fail(
                                Error::Type,
                                "constructor initializer pack contains no "
                                "parameter packs"
                            );
                        }
                        std::size_t icnt = pack_size(ipacks.front());
                        for (auto psym : ipacks)
                        {
                            if (pack_size(psym) != icnt)
                            {
                                fail(
                                    Error::Type,
                                    "mismatched pack lengths in constructor "
                                    "initializer"
                                );
                            }
                        }
                        for (std::size_t idx = 0; idx < icnt; ++idx)
                        {
                            SuppressPublish sp_guard(*this);
                            auto            step_scope =
                                scopes_.create(file, scope);

                            struct CloseStep
                            {
                                Scopes& s;
                                ScopeId id;

                                ~CloseStep()
                                {
                                    s.close(id);
                                }
                            } close_step{scopes_, step_scope};

                            auto owner_members_bt =
                                nominal_scopes_.contains(
                                    types_.get(type).entity
                                )
                                    ? nominal_scopes_.at(
                                          types_.get(type).entity
                                      )
                                    : members;
                            auto bt_parent =
                                owner_members_bt
                                        && scopes_.parent(owner_members_bt)
                                    ? scopes_.parent(owner_members_bt)
                                    : scope;
                            auto bt_scope = scopes_.create(file, bt_parent);

                            struct CloseBtStep
                            {
                                Scopes& s;
                                ScopeId id;

                                ~CloseBtStep()
                                {
                                    s.close(id);
                                }
                            } close_bt_step{scopes_, bt_scope};

                            BoundTypes ibound(*this);
                            for (auto psym : ipacks)
                            {
                                auto ap = active_packs_.find(psym);
                                if (ap == active_packs_.end())
                                {
                                    continue;
                                }
                                auto& pd  = scopes_.get(psym);
                                auto& arg = ap->second[idx];
                                if (arg.kind == templates::ArgKind::Type)
                                {
                                    ibound.add(scopes_.declare(
                                        bt_scope,
                                        {pd.name,
                                         NameKind::Type,
                                         arg.type,
                                         pd.syntax,
                                         file,
                                         0}
                                    ));
                                }
                                else if (arg.kind == templates::ArgKind::Value)
                                {
                                    ibound.add(scopes_.declare(
                                        bt_scope,
                                        {pd.name,
                                         NameKind::Variable,
                                         types_.qualify(arg.type, CV::Const),
                                         pd.syntax,
                                         file,
                                         0,
                                         {},
                                         false,
                                         arg.value}
                                    ));
                                }
                                else if (arg.kind == templates::ArgKind::Meta)
                                {
                                    bind_reflection_nttp(
                                        bt_scope,
                                        pd.name,
                                        pd.syntax,
                                        file,
                                        0,
                                        arg
                                    );
                                }
                            }
                            TypeId resolved_bt{};
                            if (cod)
                            {
                                try
                                {
                                    if (auto sids = tree.collect(
                                            cod,
                                            "simple-template-id",
                                            opt_.max_region_nodes
                                        );
                                        !sids.empty())
                                    {
                                        NodeId outer_sid = sids.front();
                                        for (auto c : sids)
                                        {
                                            if (tree.get(c).span.range.length
                                                > tree.get(outer_sid)
                                                      .span.range.length)
                                            {
                                                outer_sid = c;
                                            }
                                        }
                                        NodeId qual = tree.direct(
                                            cod,
                                            "nested-name-specifier"
                                        );
                                        resolved_bt = types_.unqualify(
                                            instantiate_type(
                                                tree,
                                                outer_sid,
                                                bt_scope,
                                                qual
                                            )
                                        );
                                    }
                                    else
                                    {
                                        auto bsp =
                                            specifiers(tree, cod, bt_scope);
                                        if (bsp.type)
                                        {
                                            resolved_bt =
                                                types_.unqualify(bsp.type);
                                        }
                                    }
                                }
                                catch (...)
                                {}
                            }
                            bool matched = false;
                            for (std::size_t vi = 0;
                                 vi < r->virtual_bases.size() && !matched;
                                 ++vi)
                            {
                                if (resolved_bt
                                    && types_.unqualify(r->virtual_bases[vi])
                                           == resolved_bt)
                                {
                                    vbase_pack_inits.emplace(
                                        vi,
                                        PackBaseInit{item, ipacks, idx}
                                    );
                                    matched = true;
                                }
                            }
                            for (std::size_t bi = 0;
                                 bi < r->bases.size() && !matched;
                                 ++bi)
                            {
                                if (r->bases[bi].is_virtual)
                                {
                                    continue;
                                }
                                if (resolved_bt
                                    && types_.unqualify(r->bases[bi].type)
                                           == resolved_bt)
                                {
                                    base_pack_inits.emplace(
                                        bi,
                                        PackBaseInit{item, ipacks, idx}
                                    );
                                    matched = true;
                                }
                            }
                            if (!matched)
                            {
                                fail(
                                    Error::Type,
                                    "unknown constructor member initializer"
                                );
                            }
                        }
                        continue;
                    }
                    auto   key      = tree.direct(item, "mem-initializer-id");
                    auto   key_toks = tree.tokens(key, 32);
                    auto   name     = key_toks.empty()
                                          ? std::string{}
                                          : tree.identifier(key_toks.back());
                    TypeId resolved_base_t{};
                    if (auto cod = tree.direct(key, "class-or-decltype"))
                    {
                        try
                        {
                            auto bsp = specifiers(tree, cod, scope);
                            if (bsp.type)
                            {
                                resolved_base_t = types_.unqualify(bsp.type);
                            }
                        }
                        catch (...)
                        {}
                        if (!resolved_base_t && key_toks.size() >= 3)
                        {
                            bool                     abs = false;
                            std::vector<std::string> qn;
                            bool                     qok = true;
                            for (auto tk : key_toks)
                            {
                                if (tree.get(tk).token
                                    == Token::ScopeResolution)
                                {
                                    if (qn.empty())
                                    {
                                        abs = true;
                                    }
                                }
                                else if (
                                    tree.get(tk).token == Token::Identifier
                                )
                                {
                                    qn.push_back(tree.identifier(tk));
                                }
                                else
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
                                    tree.get(key).span.range.begin,
                                    abs
                                );
                                if (qr.status == Status::Valid
                                    && qr.symbols.size() == 1
                                    && scopes_.get(qr.symbols.front()).kind
                                           == NameKind::Type)
                                {
                                    resolved_base_t = types_.unqualify(
                                        scopes_.get(qr.symbols.front()).type
                                    );
                                }
                            }
                        }
                    }
                    if ((resolved_base_t
                         && resolved_base_t == types_.unqualify(type))
                        || (!resolved_base_t && key_toks.size() == 1
                            && name == tree.identifier(src.name)))
                    {
                        if (tree.collect(
                                    list,
                                    "mem-initializer",
                                    opt_.max_region_nodes
                            )
                                .size()
                            != 1)
                        {
                            fail(
                                Error::Type,
                                "delegating initializer must be the only "
                                "initializer"
                            );
                        }
                        Init delegate;
                        if (auto braces = tree.direct(item, "braced-init-list"))
                        {
                            delegate = {braces, true};
                        }
                        else if (
                            auto expr = tree.direct(item, "expression-list")
                        )
                        {
                            delegate = {expr, false, true};
                        }
                        else
                        {
                            delegate.paren = true;
                        }
                        auto target = construct_record(
                            tree,
                            b.this_object,
                            delegate,
                            scope,
                            b,
                            true
                        );
                        if (target == vm::invalid)
                        {
                            fail(
                                Error::Unsupported,
                                "delegation by implicit copy"
                            );
                        }
                        delegation_edges_.emplace(function, target);
                        arm_destructor(b, b.this_object, true);
                        delegated = true;
                        continue;
                    }
                    auto m_it = resolved_base_t ? r->members.end()
                                                : std::ranges::find_if(
                                                      r->members,
                                                      [&](auto& m)
                                                      {
                                                          return m.name == name;
                                                      }
                                                  );
                    if (m_it == r->members.end())
                    {
                        bool found_other = false;
                        for (std::size_t ui = 0;
                             ui < r->members.size() && !found_other;
                             ++ui)
                        {
                            if (!r->members[ui].name.starts_with(
                                    "__anon_union_"
                                ))
                            {
                                continue;
                            }
                            auto* ur = types_.record(r->members[ui].type);
                            if (!ur)
                            {
                                continue;
                            }
                            for (std::size_t umi = 0; umi < ur->members.size();
                                 ++umi)
                            {
                                if (ur->members[umi].name == name)
                                {
                                    Init uinit;
                                    bool is_rec_u =
                                        types_.get(ur->members[umi].type).kind
                                        == TypeKind::Record;
                                    if (auto braces = tree.direct(
                                            item,
                                            "braced-init-list"
                                        ))
                                    {
                                        uinit = {braces, true};
                                    }
                                    else if (
                                        auto expr =
                                            tree.direct(item, "expression-list")
                                    )
                                    {
                                        if (is_rec_u)
                                        {
                                            uinit = {expr, false, true};
                                        }
                                        else
                                        {
                                            auto items = tree.collect(
                                                expr,
                                                "initializer-clause",
                                                2
                                            );
                                            if (items.size() != 1)
                                            {
                                                fail(
                                                    Error::Type,
                                                    "scalar member initializer "
                                                    "requires one argument"
                                                );
                                            }
                                            uinit = clause_init(
                                                tree,
                                                items.front()
                                            );
                                            auto expr_toks = tree.tokens(
                                                expr,
                                                opt_.max_region_nodes
                                            );
                                            auto item_end =
                                                tree.get(items.front())
                                                    .span.range.end();
                                            auto ntk = std::ranges::find_if(
                                                expr_toks,
                                                [&](NodeId tk)
                                                {
                                                    return tree.get(tk)
                                                               .span.range
                                                               .begin
                                                           >= item_end;
                                                }
                                            );
                                            if (ntk != expr_toks.end()
                                                && tree.get(*ntk).token
                                                       == Token::Ellipsis)
                                            {
                                                uinit.pack_expand = true;
                                            }
                                        }
                                    }
                                    else
                                    {
                                        uinit.paren = true;
                                    }
                                    anon_union_inits.emplace(
                                        ui,
                                        std::pair{umi, uinit}
                                    );
                                    found_other = true;
                                    break;
                                }
                            }
                        }
                        auto make_base_init = [&]()
                        {
                            Init binit;
                            if (auto braces =
                                    tree.direct(item, "braced-init-list"))
                            {
                                binit = {braces, true};
                            }
                            else if (
                                auto expr = tree.direct(item, "expression-list")
                            )
                            {
                                binit = {expr, false, true};
                            }
                            else
                            {
                                binit.paren = true;
                            }
                            return binit;
                        };
                        for (std::size_t vi = 0;
                             vi < r->virtual_bases.size() && !found_other;
                             ++vi)
                        {
                            auto vt    = types_.unqualify(r->virtual_bases[vi]);
                            bool match = resolved_base_t
                                             ? (vt == resolved_base_t)
                                             : (reflection_identifier(
                                                    {ReflectKind::Type, vt}
                                                )
                                                == name);
                            if (match)
                            {
                                vbase_inits.emplace(vi, make_base_init());
                                found_other = true;
                                break;
                            }
                        }
                        for (std::size_t bi = 0;
                             bi < r->bases.size() && !found_other;
                             ++bi)
                        {
                            if (r->bases[bi].is_virtual)
                            {
                                continue;
                            }
                            auto bt    = types_.unqualify(r->bases[bi].type);
                            bool match = resolved_base_t
                                             ? (bt == resolved_base_t)
                                             : (reflection_identifier(
                                                    {ReflectKind::Type, bt}
                                                )
                                                == name);
                            if (match)
                            {
                                base_inits.emplace(bi, make_base_init());
                                found_other = true;
                                break;
                            }
                        }
                        if (!found_other)
                        {
                            fail(
                                Error::Type,
                                "unknown constructor member initializer"
                            );
                        }
                        continue;
                    }
                    Init init;
                    bool is_rec_member =
                        types_.get(m_it->type).kind == TypeKind::Record;
                    if (auto braces = tree.direct(item, "braced-init-list"))
                    {
                        init = {braces, true};
                    }
                    else if (auto expr = tree.direct(item, "expression-list"))
                    {
                        if (is_rec_member)
                        {
                            init = {expr, false, true};
                        }
                        else
                        {
                            auto items =
                                tree.collect(expr, "initializer-clause", 2);
                            if (items.size() != 1)
                            {
                                fail(
                                    Error::Type,
                                    "scalar member initializer requires one "
                                    "argument"
                                );
                            }
                            init = clause_init(tree, items.front());
                            auto expr_toks =
                                tree.tokens(expr, opt_.max_region_nodes);
                            auto item_end =
                                tree.get(items.front()).span.range.end();
                            auto ntk = std::ranges::find_if(
                                expr_toks,
                                [&](NodeId tk)
                                {
                                    return tree.get(tk).span.range.begin
                                           >= item_end;
                                }
                            );
                            if (ntk != expr_toks.end()
                                && tree.get(*ntk).token == Token::Ellipsis)
                            {
                                init.pack_expand = true;
                            }
                        }
                    }
                    else
                    {
                        init.paren = true;
                    }
                    if (!inits.emplace(name, init).second)
                    {
                        fail(
                            Error::Type,
                            "duplicate constructor member initializer"
                        );
                    }
                }
            }
            if (!delegated && r->is_union)
            {
                if (inits.size() > 1)
                {
                    fail(
                        Error::Type,
                        "union constructor can initialize at most one member"
                    );
                }
                if (!inits.empty())
                {
                    auto& [mname, minit] = *inits.begin();
                    auto m_it            = std::ranges::find_if(
                        r->members,
                        [&](auto& m)
                        {
                            return m.name == mname;
                        }
                    );
                    if (m_it == r->members.end())
                    {
                        fail(
                            Error::Type,
                            "unknown union constructor member initializer"
                        );
                    }
                    auto           mi = std::size_t(m_it - r->members.begin());
                    FullExpression full(*this, b);
                    auto           act = b.reg();
                    b.emit(
                        {.op  = vm::Op::ActivateUnionMember,
                         .dst = act,
                         .a   = b.objects[b.this_object].address,
                         .aux = std::uint32_t(mi)}
                    );
                    auto uchild = project_object(b, m_it->type, act);
                    if (minit.pack_expand)
                    {
                        auto pvals = expand_pack_argument(
                            tree,
                            minit.expression,
                            scope,
                            b
                        );
                        if (pvals.size() != 1)
                        {
                            fail(
                                Error::Type,
                                "scalar member initializer requires one "
                                "argument"
                            );
                        }
                        initialize_leaf(b, uchild, pvals.front());
                    }
                    else
                    {
                        initialize_object(
                            tree,
                            uchild,
                            minit,
                            scope,
                            b,
                            minit.paren
                        );
                    }
                    full.finish();
                }
                else
                {
                    for (std::size_t mi = 0; mi < r->members.size(); ++mi)
                    {
                        auto& m = r->members[mi];
                        if (!member_has_default(m.syntax))
                        {
                            continue;
                        }
                        FullExpression full(*this, b);
                        auto           act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = b.objects[b.this_object].address,
                             .aux = std::uint32_t(mi)}
                        );
                        auto uchild = project_object(b, m.type, act);
                        if (auto def = default_members_.find(m.syntax);
                            def != default_members_.end())
                        {
                            initialize_leaf(
                                b,
                                uchild,
                                {{m.type}, b.integer(def->second)}
                            );
                        }
                        else if (
                            auto fdef = default_float_members_.find(m.syntax);
                            fdef != default_float_members_.end()
                        )
                        {
                            initialize_leaf(
                                b,
                                uchild,
                                {{m.type}, b.floating(fdef->second)}
                            );
                        }
                        else if (
                            auto edef = default_expr_members_.find(m.syntax);
                            edef != default_expr_members_.end()
                        )
                        {
                            SuppressPublish sp_guard(*this);
                            auto            di = initializer_expression(
                                tree,
                                edef->second.first,
                                types_.get(m.type).kind == TypeKind::Record
                            );
                            initialize_object(
                                tree,
                                uchild,
                                di,
                                edef->second.second,
                                b
                            );
                        }
                        else if (zero_default_members_.contains(m.syntax))
                        {
                            initialize_object(tree, uchild, {}, scope, b, true);
                        }
                        full.finish();
                        break;
                    }
                }
            }
            else if (!delegated)
            {
                auto apply_pack_base_init =
                    [&](std::uint32_t obj, PackBaseInit const& pi)
                {
                    auto file       = tree.get(src.syntax).span.file;
                    auto step_scope = scopes_.create(file, scope);

                    struct CloseStep
                    {
                        Scopes& s;
                        ScopeId id;

                        ~CloseStep()
                        {
                            s.close(id);
                        }
                    } close_step{scopes_, step_scope};

                    BoundTypes pbound(*this);
                    for (auto psym : pi.packs)
                    {
                        auto& pd = scopes_.get(psym);
                        if (auto it = active_packs_.find(psym);
                            it != active_packs_.end())
                        {
                            auto& arg = it->second[pi.index];
                            if (arg.kind == templates::ArgKind::Type)
                            {
                                pbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Type,
                                     arg.type,
                                     pd.syntax,
                                     file,
                                     0}
                                ));
                            }
                            else if (arg.kind == templates::ArgKind::Value)
                            {
                                pbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Variable,
                                     types_.qualify(arg.type, CV::Const),
                                     pd.syntax,
                                     file,
                                     0,
                                     {},
                                     false,
                                     arg.value}
                                ));
                            }
                            else if (arg.kind == templates::ArgKind::Meta)
                            {
                                bind_reflection_nttp(
                                    step_scope,
                                    pd.name,
                                    pd.syntax,
                                    file,
                                    0,
                                    arg
                                );
                            }
                        }
                        else if (
                            runtime_packs_.contains(psym)
                            || global_packs_.contains(psym)
                        )
                        {
                            auto pe   = pack_element(psym, pi.index, b);
                            auto esym = scopes_.declare(
                                step_scope,
                                {pd.name,
                                 NameKind::Variable,
                                 pe.expr.type,
                                 pd.syntax,
                                 file,
                                 0}
                            );
                            if (types_.record(pe.expr.type)
                                && pe.object != vm::invalid)
                            {
                                b.record_locals.emplace(esym, pe.object);
                            }
                            else if (pe.address != vm::invalid)
                            {
                                b.reference_locals.emplace(esym, pe.address);
                            }
                            else
                            {
                                b.locals.emplace(esym, pe.reg);
                            }
                        }
                    }
                    Init binit;
                    if (auto braces = tree.direct(pi.item, "braced-init-list"))
                    {
                        binit = {braces, true};
                    }
                    else if (
                        auto expr = tree.direct(pi.item, "expression-list")
                    )
                    {
                        binit = {expr, false, true};
                    }
                    else
                    {
                        binit.paren = true;
                    }
                    SuppressPublish sp_guard(*this);
                    initialize_object(
                        tree,
                        obj,
                        binit,
                        step_scope,
                        b,
                        binit.paren
                    );
                };
                if (has_vbase_in_charge && !r->virtual_bases.empty())
                {
                    auto br =
                        b.emit({.op = vm::Op::Branch, .a = in_charge_reg});
                    b.code[br].b = b.pc();
                    for (std::size_t vi = 0; vi < r->virtual_bases.size(); ++vi)
                    {
                        auto anchor = types_.unqualify(r->virtual_bases[vi]);
                        std::optional<SubobjectPath> vpath;
                        walk_bases(
                            type,
                            [&](TypeId                         cand,
                                std::span<std::uint32_t const> route)
                            {
                                if (!vpath && types_.unqualify(cand) == anchor)
                                {
                                    vpath = SubobjectPath(
                                        route.begin(),
                                        route.end()
                                    );
                                }
                            }
                        );
                        if (!vpath || vpath->empty())
                        {
                            fail(Error::Conflict, "missing virtual base path");
                        }
                        auto vobj = base_objs.at((*vpath)[0]);
                        for (std::size_t si = 1; si < vpath->size(); ++si)
                        {
                            vobj = b.objects.at(vobj).children.at((*vpath)[si]);
                        }
                        b.objects[vobj].is_base_subobject = true;
                        FullExpression full(*this, b);
                        if (auto vpit = vbase_pack_inits.find(vi);
                            vpit != vbase_pack_inits.end())
                        {
                            apply_pack_base_init(vobj, vpit->second);
                        }
                        else if (auto vit = vbase_inits.find(vi);
                                 vit != vbase_inits.end())
                        {
                            initialize_object(
                                tree,
                                vobj,
                                vit->second,
                                scope,
                                b,
                                vit->second.paren
                            );
                        }
                        else
                        {
                            initialize_object(tree, vobj, {}, scope, b);
                        }
                        full.finish();
                    }
                    b.code[br].aux = b.pc();
                }
                for (std::size_t bi = 0; bi < base_objs.size(); ++bi)
                {
                    if (r->bases[bi].is_virtual)
                    {
                        continue;
                    }
                    FullExpression full(*this, b);
                    if (auto bpit = base_pack_inits.find(bi);
                        bpit != base_pack_inits.end())
                    {
                        apply_pack_base_init(base_objs[bi], bpit->second);
                    }
                    else if (auto bit = base_inits.find(bi);
                             bit != base_inits.end())
                    {
                        initialize_object(
                            tree,
                            base_objs[bi],
                            bit->second,
                            scope,
                            b,
                            bit->second.paren
                        );
                    }
                    else
                    {
                        initialize_object(tree, base_objs[bi], {}, scope, b);
                    }
                    full.finish();
                }
                for (std::size_t i = 0; i < fields.size(); ++i)
                {
                    FullExpression full(*this, b);
                    auto&          m = r->members[i];
                    if (auto uit = anon_union_inits.find(i);
                        uit != anon_union_inits.end())
                    {
                        auto* ur  = types_.record(m.type);
                        auto  umi = uit->second.first;
                        auto  act = b.reg();
                        b.emit(
                            {.op  = vm::Op::ActivateUnionMember,
                             .dst = act,
                             .a   = b.objects.at(fields[i]).address,
                             .aux = std::uint32_t(umi)}
                        );
                        auto uchild =
                            project_object(b, ur->members[umi].type, act);
                        if (uit->second.second.pack_expand)
                        {
                            auto pvals = expand_pack_argument(
                                tree,
                                uit->second.second.expression,
                                scope,
                                b
                            );
                            if (pvals.size() != 1)
                            {
                                fail(
                                    Error::Type,
                                    "scalar member initializer requires one "
                                    "argument"
                                );
                            }
                            initialize_leaf(b, uchild, pvals.front());
                        }
                        else
                        {
                            initialize_object(
                                tree,
                                uchild,
                                uit->second.second,
                                scope,
                                b,
                                uit->second.second.paren
                            );
                        }
                        full.finish();
                        continue;
                    }
                    auto init = inits.find(m.name);
                    if (init != inits.end())
                    {
                        if (init->second.pack_expand)
                        {
                            auto pvals = expand_pack_argument(
                                tree,
                                init->second.expression,
                                scope,
                                b
                            );
                            if (pvals.size() != 1)
                            {
                                fail(
                                    Error::Type,
                                    "scalar member initializer requires one "
                                    "argument"
                                );
                            }
                            initialize_leaf(b, fields[i], pvals.front());
                        }
                        else
                        {
                            initialize_object(
                                tree,
                                fields[i],
                                init->second,
                                scope,
                                b,
                                init->second.paren
                            );
                        }
                    }
                    else if (
                        auto def = default_members_.find(m.syntax);
                        def != default_members_.end()
                    )
                    {
                        initialize_leaf(
                            b,
                            fields[i],
                            {{m.type}, b.integer(def->second)}
                        );
                    }
                    else if (
                        auto fdef = default_float_members_.find(m.syntax);
                        fdef != default_float_members_.end()
                    )
                    {
                        initialize_leaf(
                            b,
                            fields[i],
                            {{m.type}, b.floating(fdef->second)}
                        );
                    }
                    else if (
                        auto edef = default_expr_members_.find(m.syntax);
                        edef != default_expr_members_.end()
                    )
                    {
                        SuppressPublish sp_guard(*this);
                        auto            di = initializer_expression(
                            tree,
                            edef->second.first,
                            types_.get(m.type).kind == TypeKind::Record
                        );
                        initialize_object(
                            tree,
                            fields[i],
                            di,
                            edef->second.second,
                            b
                        );
                    }
                    else if (zero_default_members_.contains(m.syntax))
                    {
                        initialize_object(tree, fields[i], {}, scope, b, true);
                    }
                    else
                    {
                        initialize_object(tree, fields[i], {}, scope, b);
                    }
                    full.finish();
                }
            }
        }
        bool constant = src.constant || src.form == SpecialBody::Defaulted;
        FunctionContext ctx{types_.builtin(Builtin::Void), b, {}, constant};
        if (auto compound = tree.direct(src.body, "compound-statement"))
        {
            statement(tree, compound, scope, ctx);
        }
        cleanup(b, 0);
        b.object_scopes.pop_back();
        b.emit({.op = vm::Op::ReturnVoid});
        scopes_.close(scope);
        functions_[function] = std::move(b).finish(constant);
        publish_type(src.syntax, dec.type);
        publish_type(src.name, dec.type);
        publish(
            src.name,
            st::Field(st::Facet::Binding),
            st::Value::node(src.syntax)
        );
        ++stats_.functions;
    }

    bool Session::is_special_definition(
        Tree&            tree,
        NodeId           n,
        std::string_view class_name
    )
    {
        auto d = tree.direct(n, "declarator");
        if (!d)
        {
            return false;
        }
        auto names = tree.collect(d, "declarator-id", opt_.max_region_nodes);
        if (names.empty())
        {
            return false;
        }
        auto ts = tree.tokens(names.front(), opt_.max_region_nodes);
        return !ts.empty()
               && ((ts.size() == 1)
                   || (ts.size() == 2 && tree.spelling(ts.front()) == "~"))
               && tree.get(ts.back()).token == Token::Identifier
               && tree.identifier(ts.back()) == class_name;
    }

    bool Session::covariant_return(TypeId derived, TypeId base)
    {
        if (derived == base)
        {
            return true;
        }
        auto& d = types_.get(derived);
        auto& b = types_.get(base);
        if (d.kind != b.kind
            || (d.kind != TypeKind::Pointer && d.kind != TypeKind::LReference
                && d.kind != TypeKind::RReference)
            || d.cv != b.cv)
        {
            return false;
        }
        auto& dt = types_.get(d.element);
        auto& bt = types_.get(b.element);
        if (dt.kind != TypeKind::Record || bt.kind != TypeKind::Record
            || !contains(bt.cv, dt.cv) || !types_.record(d.element)
            || !types_.record(b.element))
        {
            return false;
        }
        auto path = base_path(types_, d.element, b.element);
        return path.status == Status::Valid && path.accessible;
    }

    Session::FinalOverride Session::final_override(
        TypeId                         dynamic,
        TypeId                         owner,
        Method const&                  method,
        std::span<std::uint32_t const> path
    )
    {
        auto        current = types_.unqualify(dynamic);
        std::size_t i       = 0;
        if (auto* r = types_.record(dynamic); r && !r->virtual_bases.empty())
        {
            auto target = subobject_identity(dynamic, path);
            std::map<SubobjectIdentity, FinalOverride> candidates;
            std::set<SubobjectIdentity>                dominated;
            std::size_t fuel = opt_.max_region_nodes;
            walk_bases(
                dynamic,
                [&](TypeId t, std::span<std::uint32_t const> route)
                {
                    if (t != owner
                        || subobject_identity(dynamic, route) != target)
                    {
                        return;
                    }
                    auto cls  = types_.unqualify(dynamic);
                    bool seen = false;
                    for (std::size_t j = 0; j <= route.size(); ++j)
                    {
                        if (!fuel--)
                        {
                            fail(Error::Budget, "final overrider DAG budget");
                        }
                        auto it = record_methods_.find(types_.get(cls).entity);
                        if (it != record_methods_.end())
                        {
                            auto m = std::ranges::find_if(
                                it->second,
                                [&](auto& m)
                                {
                                    return m.dispatch != vm::invalid
                                           && same_virtual_signature(m, method);
                                }
                            );
                            if (m != it->second.end())
                            {
                                auto prefix = route.first(j);
                                auto id = subobject_identity(dynamic, prefix);
                                candidates.try_emplace(
                                    id,
                                    FinalOverride{
                                        &*m,
                                        SubobjectPath(
                                            prefix.begin(),
                                            prefix.end()
                                        )
                                    }
                                );
                                if (seen)
                                {
                                    dominated.insert(id);
                                }
                                seen = true;
                            }
                        }
                        if (j < route.size())
                        {
                            cls = types_.record(cls)->bases[route[j]].type;
                        }
                    }
                },
                true
            );
            std::optional<FinalOverride> final;
            for (auto& [id, c] : candidates)
            {
                if (!dominated.contains(id))
                {
                    if (final)
                    {
                        fail(
                            Error::Type,
                            "multiple final overriders of shared virtual base"
                        );
                    }
                    final = c;
                }
            }
            if (!final)
            {
                fail(Error::Conflict, "missing final overrider");
            }
            return *final;
        }
        for (;;)
        {
            if (i >= opt_.depth)
            {
                fail(Error::Budget, "virtual override depth");
            }
            if (auto found = record_methods_.find(types_.get(current).entity);
                found != record_methods_.end())
            {
                auto candidate = std::ranges::find_if(
                    found->second,
                    [&](auto& m)
                    {
                        return m.dispatch != vm::invalid
                               && same_virtual_signature(m, method);
                    }
                );
                if (candidate != found->second.end())
                {
                    return {
                        &*candidate,
                        SubobjectPath(path.begin(), path.begin() + i)
                    };
                }
            }
            if (i == path.size())
            {
                if (current != owner)
                {
                    fail(Error::Conflict, "virtual slot owner mismatch");
                }
                return {&method, SubobjectPath(path.begin(), path.begin() + i)};
            }
            auto* rr = types_.record(current);
            if (!rr || path[i] >= rr->bases.size())
            {
                fail(Error::Conflict, "virtual receiver path missing");
            }
            current = rr->bases[path[i++]].type;
        }
    }

    bool Session::abstract_record(TypeId dynamic)
    {
        auto* r = types_.record(dynamic);
        if (!r || !r->traits.polymorphic)
        {
            return false;
        }
        bool abstract = false;
        walk_bases(
            dynamic,
            [&](TypeId current, std::span<std::uint32_t const> path)
            {
                if (abstract)
                {
                    return;
                }
                if (auto it = record_methods_.find(types_.get(current).entity);
                    it != record_methods_.end())
                {
                    for (auto& m : it->second)
                    {
                        if (m.pure
                            && final_override(dynamic, current, m, path)
                                   .method->pure)
                        {
                            abstract = true;
                            break;
                        }
                    }
                }
            },
            true
        );
        return abstract;
    }

    void Session::build_dispatch_thunks(std::vector<vm::Function>& fs)
    {
        // Reuse the same base paths for every slot declared by an owner.
        // Charge path cells against the VM instruction budget so a wide or
        // exponentially repeated hierarchy cannot grow an unbounded cache.
        std::map<TypeId, std::map<TypeId, std::vector<SubobjectPath>>> routes;
        std::size_t fuel = opt_.vm.instructions;
        for (auto dynamic : polymorphic_types_)
        {
            if (abstract_record(dynamic))
            {
                continue;
            }
            bool shared = !types_.record(dynamic)->virtual_bases.empty();
            std::map<TypeId, std::set<SubobjectIdentity>> seen;
            walk_bases(
                dynamic,
                [&](TypeId current, std::span<std::uint32_t const> path)
                {
                    auto it = record_methods_.find(types_.get(current).entity);
                    if (it == record_methods_.end()
                        || std::ranges::none_of(
                            it->second,
                            [](auto& m)
                            {
                                return m.dispatch != vm::invalid;
                            }
                        ))
                    {
                        return;
                    }
                    if (shared
                        && !seen[current]
                                .insert(subobject_identity(dynamic, path))
                                .second)
                    {
                        return;
                    }
                    auto cost = path.size() + 1;
                    if (cost > fuel)
                    {
                        fail(
                            Error::Budget,
                            "virtual dispatch path cache budget"
                        );
                    }
                    fuel -= cost;
                    routes[current][dynamic].emplace_back(
                        path.begin(),
                        path.end()
                    );
                },
                true
            );
        }
        for (auto owner : polymorphic_types_)
        {
            auto it = record_methods_.find(types_.get(owner).entity);
            if (it == record_methods_.end())
            {
                continue;
            }
            for (auto& method : it->second)
            {
                if (method.dispatch == vm::invalid)
                {
                    continue;
                }
                Builder b(opt_.lowering);
                auto&   sig  = types_.get(method.declaration.type);
                b.parameters = std::uint32_t(sig.parameters.size() + 1);
                for (std::uint32_t i = 0; i < b.parameters; ++i)
                {
                    (void)b.reg();
                }
                auto root = b.reg();
                b.emit({.op = vm::Op::RecordRoot, .dst = root, .a = 0});
                auto tag = b.reg();
                b.emit({.op = vm::Op::RecordTag, .dst = tag, .a = root});

                struct Route
                {
                    SubobjectPath path;
                    FinalOverride target;
                };

                struct Entry
                {
                    TypeId             dynamic;
                    std::vector<Route> routes;
                };

                std::vector<Entry> entries;
                if (auto found = routes.find(owner); found != routes.end())
                {
                    for (auto& [dynamic, paths] : found->second)
                    {
                        Entry entry{dynamic, {}};
                        for (auto& path : paths)
                        {
                            entry.routes.push_back(
                                {path,
                                 final_override(dynamic, owner, method, path)}
                            );
                        }
                        entries.push_back(std::move(entry));
                    }
                }
                std::ranges::sort(
                    entries,
                    {},
                    [](auto& e)
                    {
                        return e.dynamic.slot;
                    }
                );
                auto project_route = [&](std::span<std::uint32_t const> path)
                {
                    auto receiver = root;
                    for (auto slot : path)
                    {
                        auto next = b.reg();
                        b.emit(
                            {.op  = vm::Op::Project,
                             .dst = next,
                             .a   = receiver,
                             .aux = slot}
                        );
                        receiver = next;
                    }
                    return receiver;
                };
                auto emit = [&](auto&&      self,
                                std::size_t first,
                                std::size_t last) -> void
                {
                    if (first == last)
                    {
                        b.emit({.op = vm::Op::Unsupported});
                        return;
                    }
                    if (last - first > 1)
                    {
                        auto mid = first + (last - first) / 2;
                        auto cmp = b.binary(
                            vm::Op::Lt,
                            tag,
                            b.integer(
                                Integer::make(
                                    {32, false, false},
                                    entries[mid].dynamic.slot
                                )
                            )
                        );
                        auto branch = b.emit({.op = vm::Op::Branch, .a = cmp});
                        b.code[branch].b = b.pc();
                        self(self, first, mid);
                        b.code[branch].aux = b.pc();
                        self(self, mid, last);
                        return;
                    }
                    auto& entry = entries[first];
                    auto  test  = b.binary(
                        vm::Op::Eq,
                        tag,
                        b.integer(
                            Integer::make(
                                {32, false, false},
                                entry.dynamic.slot
                            )
                        )
                    );
                    auto branch = b.emit({.op = vm::Op::Branch, .a = test});
                    b.code[branch].b = b.pc();
                    for (auto& route : entry.routes)
                    {
                        std::uint32_t match = vm::invalid;
                        if (entry.routes.size() > 1)
                        {
                            auto slot = project_route(route.path);
                            auto same = b.binary(vm::Op::Eq, slot, 0);
                            match = b.emit({.op = vm::Op::Branch, .a = same});
                            b.code[match].b = b.pc();
                        }
                        auto receiver = project_route(
                            std::span<std::uint32_t const>(
                                route.target.receiver
                            )
                        );
                        std::vector<std::uint32_t> args{receiver};
                        for (std::uint32_t i = 1; i < b.parameters; ++i)
                        {
                            args.push_back(i);
                        }
                        auto result =
                            hidden_call(b, route.target.method->function, args);
                        auto actual =
                            types_.get(route.target.method->declaration.type)
                                .element;
                        if (actual != sig.element)
                        {
                            auto& from = types_.get(actual);
                            auto& to   = types_.get(sig.element);
                            result     = adjust_base(
                                b,
                                result,
                                from.element,
                                to.element,
                                from.kind == TypeKind::Pointer
                            );
                        }
                        if (types_.is_void(sig.element))
                        {
                            b.emit({.op = vm::Op::ReturnVoid});
                        }
                        else
                        {
                            b.emit({.op = vm::Op::Return, .a = result});
                        }
                        if (match != vm::invalid)
                        {
                            b.code[match].aux = b.pc();
                        }
                    }
                    b.code[branch].aux = b.pc();
                    b.emit({.op = vm::Op::Unsupported});
                };
                emit(emit, 0, entries.size());
                fs.at(method.dispatch) = std::move(b).finish(true);
            }
        }
        for (auto owner : polymorphic_types_)
        {
            auto oit = record_operations_.find(types_.get(owner).entity);
            if (oit == record_operations_.end() || !oit->second.destructor
                || oit->second.destructor->dispatch == vm::invalid)
            {
                continue;
            }
            auto d_dispatch = oit->second.destructor->dispatch;

            struct DtorEntry
            {
                TypeId dynamic;
            };

            std::vector<DtorEntry> dentries;
            for (auto dynamic : polymorphic_types_)
            {
                if (abstract_record(dynamic))
                {
                    continue;
                }
                if (dynamic != owner
                    && base_path(types_, dynamic, owner).status
                           != Status::Valid)
                {
                    continue;
                }
                dentries.push_back({dynamic});
            }
            std::ranges::sort(
                dentries,
                {},
                [](auto& e)
                {
                    return e.dynamic.slot;
                }
            );
            Builder b(opt_.lowering);
            b.parameters = 1;
            auto p0      = b.reg();
            auto root    = b.reg();
            b.emit({.op = vm::Op::RecordRoot, .dst = root, .a = p0});
            auto tag = b.reg();
            b.emit({.op = vm::Op::RecordTag, .dst = tag, .a = root});
            auto emit_dtor =
                [&](auto&& self, std::size_t first, std::size_t last) -> void
            {
                if (first == last)
                {
                    b.emit({.op = vm::Op::ReturnVoid});
                    return;
                }
                if (last - first > 1)
                {
                    auto mid = first + (last - first) / 2;
                    auto cmp = b.binary(
                        vm::Op::Lt,
                        tag,
                        b.integer(
                            Integer::make(
                                {32, false, false},
                                dentries[mid].dynamic.slot
                            )
                        )
                    );
                    auto br      = b.emit({.op = vm::Op::Branch, .a = cmp});
                    b.code[br].b = b.pc();
                    self(self, first, mid);
                    b.code[br].aux = b.pc();
                    self(self, mid, last);
                    return;
                }
                auto& e    = dentries[first];
                auto  test = b.binary(
                    vm::Op::Eq,
                    tag,
                    b.integer(Integer::make({32, false, false}, e.dynamic.slot))
                );
                auto br      = b.emit({.op = vm::Op::Branch, .a = test});
                b.code[br].b = b.pc();
                // Access at the delete expression uses the static type.
                // The generated virtual thunk then runs as the final
                // overrider, even when its destructor is non-public.
                b.this_object = project_object(b, e.dynamic, root);
                destroy_heap_projection(b, b.this_object);
                b.this_object = vm::invalid;
                b.emit({.op = vm::Op::ReturnVoid});
                b.code[br].aux = b.pc();
                b.emit({.op = vm::Op::ReturnVoid});
            };
            emit_dtor(emit_dtor, 0, dentries.size());
            fs.at(d_dispatch) = std::move(b).finish(true);
        }
    }

    void Session::register_method(
        Tree&   tree,
        NodeId  n,
        TypeId  type,
        ScopeId members,
        Access  access,
        NodeId  declaration_spec
    )
    {
        auto dec  = tree.direct(n, "declarator"),
             body = tree.direct(n, "function-body"),
             sp   = declaration_spec ? declaration_spec
                                     : tree.direct(n, "decl-specifier-seq");
        if (!dec)
        {
            if (auto il = tree.direct(n, "init-declarator-list"))
            {
                auto items = tree.collect(il, "init-declarator", 2);
                if (items.size() == 1)
                {
                    dec = tree.direct(items[0], "declarator");
                }
            }
        }
        bool pure = bool(declaration_spec && tree.direct(n, "pure-specifier"));
        if (auto req = tree.direct(n, "requires-clause"))
        {
            if (!satisfies_constraint(tree, req, members))
            {
                return;
            }
        }
        if (!dec || (body && tree.direct(body, "ctor-initializer")))
        {
            fail(
                Error::Unsupported,
                "member function definition outside supported subset"
            );
        }
        auto method_attrs = attributes(tree, tree.direct(n, "attribute-specifier-seq"),
                                       AttrPosition::Function, members);
        if (method_attrs.ray_export)
            fail(Error::Type, "annotate the owning Ray class");
        auto names = tree.collect(dec, "declarator-id", opt_.max_region_nodes);
        auto pqs   = tree.collect(
            dec,
            "parameters-and-qualifiers",
            opt_.max_region_nodes
        );
        if (names.empty() || pqs.empty())
        {
            fail(
                Error::Unsupported,
                "missing member function name or parameter list"
            );
        }
        auto nt = tree.tokens(names.front(), opt_.max_region_nodes);
        if (nt.empty())
        {
            fail(Error::Type, "empty member function name");
        }
        auto        token = nt.front();
        std::string name;
        bool        conversion = false, explicit_ = false, virtual_ = false,
                    override_ = false, final_ = false;
        Spec        spec;
        if (auto vs = tree.direct(n, "virt-specifier-seq"))
        {
            for (auto t : tree.tokens(vs, 4))
            {
                auto v = tree.spelling(t);
                if (v == "override" && !override_)
                {
                    override_ = true;
                }
                else if (v == "final" && !final_)
                {
                    final_ = true;
                }
                else
                {
                    fail(Error::Type, "invalid virtual specifier");
                }
            }
        }
        if (sp)
        {
            for (auto t : tree.tokens(sp, 256))
            {
                if (tree.get(t).token == Token::KwVirtual)
                {
                    if (virtual_)
                    {
                        fail(Error::Type, "duplicate virtual");
                    }
                    virtual_ = true;
                }
            }
        }
        if (auto conversion_id =
                tree.direct(names.front(), "conversion-function-id");
            conversion_id)
        {
            conversion = true;
        }
        else
        {
            auto ids = tree.collect(names.front(), "conversion-function-id", 2);
            conversion = ids.size() == 1;
        }
        if (conversion)
        {
            auto ids = tree.collect(names.front(), "conversion-type-id", 2);
            if (ids.size() != 1)
            {
                fail(Error::Conflict, "missing conversion type");
            }
            auto ct        = ids.front();
            auto type_spec = tree.direct(ct, "type-specifier-seq");
            if (!type_spec)
            {
                fail(Error::Conflict, "missing conversion type specifiers");
            }
            auto target = specifiers(tree, type_spec, members);
            if (target.automatic)
            {
                fail(Error::Type, "placeholder conversion result");
            }
            auto conversion_decl = tree.direct(ct, "conversion-declarator");
            if (conversion_decl)
            {
                std::vector<NodeId> ops;
                for (auto curr = conversion_decl; curr;
                     curr      = tree.direct(curr, "conversion-declarator"))
                {
                    if (ops.size() >= opt_.depth)
                    {
                        fail(Error::Budget, "conversion declarator depth");
                    }
                    auto op = tree.direct(curr, "ptr-operator");
                    if (!op)
                    {
                        fail(
                            Error::Conflict,
                            "conversion declarator missing pointer operator"
                        );
                    }
                    ops.push_back(op);
                }
                for (auto op : ops)
                {
                    auto ts = tree.tokens(op, 16);
                    if (ts.empty())
                    {
                        fail(Error::Conflict, "empty conversion declarator");
                    }
                    auto s0 = tree.spelling(ts.front());
                    if (s0 == "&" || s0 == "&&")
                    {
                        target.type = types_.ref(target.type, s0 == "&");
                    }
                    else if (s0 == "*")
                    {
                        CV cv = CV::None;
                        for (std::size_t i = 1; i < ts.size(); ++i)
                        {
                            auto t = tree.spelling(ts[i]);
                            if (t == "const" && !contains(cv, CV::Const))
                            {
                                cv = merge(cv, CV::Const);
                            }
                            else if (
                                t == "volatile" && !contains(cv, CV::Volatile)
                            )
                            {
                                cv = merge(cv, CV::Volatile);
                            }
                            else
                            {
                                fail(
                                    Error::Unsupported,
                                    "unsupported conversion pointer qualifier"
                                );
                            }
                        }
                        target.type = types_.pointer(target.type, cv);
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "unsupported conversion declarator"
                        );
                    }
                }
                publish_type(conversion_decl, target.type);
            }
            spec.type = target.type;
            std::vector<ByteRange> c_attr_ranges;
            std::vector<ByteRange> c_explicit_ranges;
            for (auto attr : tree.collect(
                     n,
                     "attribute-specifier-seq",
                     opt_.max_region_nodes
                 ))
            {
                c_attr_ranges.push_back(tree.get(attr).span.range);
            }
            for (auto ex : tree.collect(
                     n,
                     "explicit-specifier",
                     opt_.max_region_nodes
                 ))
            {
                if (tree.get(ex).span.range.begin
                    < tree.get(dec).span.range.begin)
                {
                    c_explicit_ranges.push_back(tree.get(ex).span.range);
                    if (auto cond = tree.direct(ex, "constant-expression"))
                    {
                        explicit_ =
                            explicit_
                            || satisfies_constraint(tree, cond, members);
                    }
                    else
                    {
                        explicit_ = true;
                    }
                }
            }
            auto in_c_attr = [&](ByteRange r)
            {
                return std::ranges::any_of(
                    c_attr_ranges,
                    [&](ByteRange a)
                    {
                        return r.begin >= a.begin && r.end() <= a.end();
                    }
                );
            };
            auto in_c_explicit = [&](ByteRange r)
            {
                return std::ranges::any_of(
                    c_explicit_ranges,
                    [&](ByteRange a)
                    {
                        return r.begin >= a.begin && r.end() <= a.end();
                    }
                );
            };
            for (auto t : tree.tokens(n, opt_.max_region_nodes))
            {
                if (tree.get(t).span.range.begin
                    >= tree.get(dec).span.range.begin)
                {
                    break;
                }
                if (in_c_attr(tree.get(t).span.range)
                    || in_c_explicit(tree.get(t).span.range))
                {
                    continue;
                }
                auto k = tree.get(t).token;
                if (k == Token::KwConstexpr)
                {
                    if (spec.constant)
                    {
                        fail(Error::Type, "duplicate constexpr");
                    }
                    spec.constant = true;
                }
                else if (k == Token::KwExplicit)
                {
                    if (explicit_)
                    {
                        fail(Error::Type, "duplicate explicit");
                    }
                    explicit_ = true;
                }
                else if (k != Token::KwInline)
                {
                    fail(Error::Unsupported, "conversion function specifier");
                }
            }
            name = "@conversion:" + std::to_string(spec.type.slot);
        }
        else
        {
            if (!sp)
            {
                fail(Error::Unsupported, "missing method return type");
            }
            spec = specifiers(tree, sp, members, true);
            if (spec.constinit_ || spec.typedef_ || spec.external
                || spec.static_ || spec.mutable_)
            {
                fail(
                    Error::Unsupported,
                    "unsupported member function specifier"
                );
            }
            if (spec.automatic)
            {
                spec.type = types_.qualify(
                    types_.nominal(TypeKind::Dependent, n),
                    spec.cv
                );
            }
        }
        if (conversion)
        {
        }
        else if (nt.size() == 1 && tree.get(token).token == Token::Identifier)
        {
            name = tree.identifier(token);
        }
        else if (tree.get(token).token == Token::KwOperator)
        {
            name = "operator";
            for (auto i = 1u; i < nt.size(); ++i)
            {
                name += tree.spelling(nt[i]);
            }
            static std::set<std::string, std::less<>> const allowed = {
                "operator=",  "operator+=",  "operator-=",  "operator*=",
                "operator/=", "operator%=",  "operator&=",  "operator|=",
                "operator^=", "operator<<=", "operator>>=", "operator+",
                "operator-",  "operator*",   "operator/",   "operator%",
                "operator&",  "operator|",   "operator^",   "operator<<",
                "operator>>", "operator==",  "operator!=",  "operator<",
                "operator>",  "operator<=",  "operator>=",  "operator<=>",
                "operator!",  "operator~",   "operator++",  "operator--",
                "operator()", "operator[]",  "operator->",  "operatorco_await"
            };
            if (!allowed.contains(name))
            {
                fail(
                    Error::Unsupported,
                    "operator outside supported member subset"
                );
            }
        }
        else
        {
            fail(Error::Unsupported, "qualified member function name");
        }
        CV   cv  = CV::None;
        char ref = 0;
        auto pq  = pqs.front();
        if (auto quals = tree.direct(pq, "cv-qualifier-seq"))
        {
            for (auto t : tree.tokens(quals, 4))
            {
                if (tree.spelling(t) != "const" || cv != CV::None)
                {
                    fail(
                        Error::Unsupported,
                        "volatile or duplicate member function qualifier"
                    );
                }
                cv = CV::Const;
            }
        }
        if (auto q = tree.direct(pq, "ref-qualifier"))
        {
            auto v = tree.single_spelling(q);
            if (v != "&" && v != "&&")
            {
                fail(Error::Unsupported, "unsupported ref qualifier");
            }
            ref = v == "&" ? '&' : 'r';
        }
        Decl d;
        {
            MethodDeclaratorContext guard(*this, token, pq);
            d = declarator(
                tree,
                dec,
                spec.type,
                members,
                spec.automatic,
                false,
                true
            );
        }
        d.decltype_auto |= spec.decltype_auto;
        bool  is_explicit_obj = false;
        Param explicit_self{};
        if (!d.parameters.empty() && d.parameters.front().explicit_object)
        {
            if (cv != CV::None || ref != 0 || virtual_ || override_ || final_
                || pure || conversion)
            {
                fail(
                    Error::Type,
                    "explicit object member function cannot have "
                    "cv/ref/virtual qualifiers"
                );
            }
            is_explicit_obj = true;
            explicit_self   = d.parameters.front();
            auto st         = explicit_self.type;
            auto referent   = types_.remove_reference(st);
            if (types_.unqualify(referent) != types_.unqualify(type))
            {
                fail(
                    Error::Unsupported,
                    "explicit object parameter must reference the owning class"
                );
            }
            cv  = contains(types_.get(referent).cv, CV::Const) ? CV::Const
                                                               : CV::None;
            ref = types_.get(st).kind == TypeKind::LReference   ? '&'
                  : types_.get(st).kind == TypeKind::RReference ? 'r'
                                                                : 0;
            d.parameters.erase(d.parameters.begin());
            auto&               old_sig = types_.get(d.type);
            std::vector<TypeId> rem(
                old_sig.parameters.begin() + 1,
                old_sig.parameters.end()
            );
            d.type = types_.function(
                old_sig.element,
                std::move(rem),
                old_sig.variadic,
                old_sig.noexcept_
            );
        }
        auto& sig = types_.get(d.type);
        if (sig.kind != TypeKind::Function || sig.variadic
            || d.name_token != token
            || sig.parameters.size() != d.parameters.size())
        {
            fail(Error::Type, "invalid member function signature");
        }
        if (types_.get(sig.element).kind == TypeKind::Array)
        {
            fail(Error::Unsupported, "array member function result by value");
        }
        for (auto p : sig.parameters)
        {
            if (types_.get(p).kind == TypeKind::Function)
            {
                fail(
                    Error::Unsupported,
                    "member function function-by-value parameter"
                );
            }
        }
        if (conversion)
        {
            if (!sig.parameters.empty() || sig.element != spec.type)
            {
                fail(Error::Type, "invalid conversion function signature");
            }
        }
        else if (name.starts_with("operator"))
        {
            auto arity = sig.parameters.size();
            if (name == "operator()" || name == "operator[]")
            {
                // Both call and subscript accept an argument list in C++23.
            }
            else if (
                name == "operator="
                || name.ends_with("=") || name == "operator/"
                || name == "operator%" || name == "operator|"
                || name == "operator^" || name == "operator<<"
                || name == "operator>>" || name == "operator<"
                || name == "operator>" || name == "operator<=>"
            )
            {
                if (arity != 1)
                {
                    fail(Error::Type, "binary member operator arity");
                }
            }
            else if (
                name == "operator!" || name == "operator~"
                || name == "operator->" || name == "operatorco_await"
            )
            {
                if (arity)
                {
                    fail(Error::Type, "unary member operator arity");
                }
            }
            else if (arity > 1)
            {
                fail(Error::Type, "member operator arity");
            }
        }
        if (std::ranges::any_of(
                scopes_.existing(members, name),
                [&](SymbolId sid)
                {
                    auto k = scopes_.get(sid).kind;
                    return k != NameKind::Template && k != NameKind::Function;
                }
            ))
        {
            fail(Error::Type, "member function conflicts with data member");
        }
        bool deleted = body && bool(tree.direct(body, "deleted-function-body"));
        bool defaulted_body = false;
        bool postfix_inc_dec =
            (name == "operator++" || name == "operator--")
            && sig.parameters.size() == 1
            && sig.parameters[0] == types_.builtin(Builtin::Int);
        if (body && !pure && !deleted
            && !tree.direct(body, "compound-statement"))
        {
            auto bts = tree.tokens(body, 4);
            if (bts.size() == 3 && tree.get(bts[1]).token == Token::KwDefault
                && (name == "operator==" || name == "operator="
                    || postfix_inc_dec))
            {
                defaulted_body = true;
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "defaulted member function requires special member "
                    "synthesis"
                );
            }
        }
        if (defaulted_body && name == "operator=" && ref == 'r'
            && graph_->profile().version == ast::LanguageVersion::Cpp29Draft)
        {
            fail(Error::Type, "defaulted assignment cannot be rvalue-qualified");
        }
        if (defaulted_body && spec.automatic)
        {
            TypeId deduced_ret{};
            if (name == "operator==")
            {
                deduced_ret = types_.builtin(Builtin::Bool);
            }
            else if (name == "operator=")
            {
                deduced_ret = types_.reference(sig.element)
                                  ? types_.ref(
                                        type,
                                        types_.get(sig.element).kind
                                            == TypeKind::LReference
                                    )
                                  : type;
            }
            else if (postfix_inc_dec)
            {
                deduced_ret = types_.reference(sig.element)
                                  ? types_.ref(
                                        type,
                                        types_.get(sig.element).kind
                                            == TypeKind::LReference
                                    )
                                  : type;
            }
            if (deduced_ret)
            {
                d.type = types_.function(
                    deduced_ret,
                    sig.parameters,
                    sig.variadic,
                    sig.noexcept_
                );
            }
        }
        auto& fsig    = types_.get(d.type);
        auto& methods = record_methods_[types_.get(type).entity];
        for (auto& old : methods)
        {
            if (old.name == name
                && types_.get(old.declaration.type).parameters
                       == fsig.parameters)
            {
                if (old.cv == cv && (old.ref == ref || !old.ref || !ref))
                {
                    fail(
                        Error::Type,
                        "duplicate or incompatible member function overload"
                    );
                }
                if (!old.explicit_object && !is_explicit_obj
                    && bool(old.ref) != bool(ref))
                {
                    fail(
                        Error::Type,
                        "mixed ref-qualified and unqualified overload"
                    );
                }
            }
        }
        if (functions_.size() >= opt_.max_functions)
        {
            fail(Error::Budget, "member function budget");
        }
        auto f = std::uint32_t(functions_.size());
        spec.constant |= method_attrs.comptime || spec.prefer_constant || prefer_constant(type);
        if (method_attrs.always_inline) required_inline_.insert(f);
        functions_.push_back({1, 0, false, {{.op = vm::Op::NonConstant}}});
        bool has_sret = !types_.reference(fsig.element)
                        && types_.get(fsig.element).kind == TypeKind::Record;
        function_returns_[f] =
            has_sret ? types_.builtin(Builtin::Void) : fsig.element;
        if (std::ranges::any_of(
                d.parameters,
                [](Param const& p)
                {
                    return bool(p.default_expr);
                }
            ))
        {
            std::vector<std::pair<NodeId, ScopeId>> defs;
            for (auto& p : d.parameters)
            {
                defs.emplace_back(p.default_expr, members);
            }
            method_default_exprs_[f] = std::move(defs);
        }
        methods.push_back(
            {std::move(name),
             n,
             body,
             token,
             std::move(d),
             access,
             cv,
             ref,
             spec.constant || spec.immediate || defaulted_body,
             spec.immediate,
             deleted,
             f,
             conversion,
             explicit_,
             vm::invalid,
             false,
             false,
             is_explicit_obj,
             explicit_self}
        );
        auto& m = methods.back();
        if (!body && spec.immediate && m.name == "via"
            && is_std_meta_intrinsic_scope(tree.get(n).span.file, members))
        {
            functions_[f] = {
                2,
                std::uint32_t(1 + fsig.parameters.size()),
                true,
                {{.op = vm::Op::NonConstant}}
            };
            native_meta_methods_.emplace(
                f,
                NativeMetaSpecial::AccessContextVia
            );
        }
        bool overrides = false;
        walk_bases(
            type,
            [&](TypeId base, std::span<std::uint32_t const>)
            {
                if (auto it = record_methods_.find(types_.get(base).entity);
                    it != record_methods_.end())
                {
                    for (auto& ancestor : it->second)
                    {
                        if (ancestor.dispatch != vm::invalid
                            && same_virtual_signature(ancestor, m))
                        {
                            overrides = true;
                            if (ancestor.final_)
                            {
                                fail(
                                    Error::Type,
                                    "override of final virtual function"
                                );
                            }
                            auto& old = types_.get(ancestor.declaration.type);
                            if (!covariant_return(fsig.element, old.element))
                            {
                                fail(
                                    Error::Type,
                                    "invalid or unsupported covariant virtual "
                                    "result"
                                );
                            }
                            if (old.noexcept_ && !fsig.noexcept_)
                            {
                                fail(
                                    Error::Type,
                                    "looser exception specification in override"
                                );
                            }
                        }
                    }
                }
            }
        );
        if (override_ && !overrides)
        {
            fail(Error::Type, "override does not override a virtual function");
        }
        if (final_ && !virtual_ && !overrides)
        {
            fail(Error::Type, "final on nonvirtual function");
        }
        if (pure && !virtual_ && !overrides)
        {
            fail(Error::Type, "pure specifier on nonvirtual function");
        }
        if (virtual_ || overrides)
        {
            if (!types_.record(type)->traits.polymorphic || deleted
                || conversion || m.name == "operator=")
            {
                fail(
                    Error::Unsupported,
                    "virtual method outside supported dispatch subset"
                );
            }
            if (functions_.size() >= opt_.max_functions)
            {
                fail(Error::Budget, "virtual thunk budget");
            }
            m.dispatch              = std::uint32_t(functions_.size());
            m.final_                = final_;
            m.pure                  = pure;
            virtual_dispatch_dirty_ = true;
            auto arity              = std::uint32_t(
                fsig.parameters.size() + 1 + (has_sret ? 1u : 0u)
            );
            functions_.push_back(
                {arity, arity, true, {{.op = vm::Op::Unsupported}}}
            );
            function_returns_[m.dispatch] =
                has_sret ? types_.builtin(Builtin::Void) : fsig.element;
        }
        publish_type(n, m.declaration.type);
    }

    void Session::compile_method(
        Tree&   tree,
        Method& m,
        TypeId  type,
        ScopeId members
    )
    {
        if (m.deleted || m.pure || !m.body)
        {
            return;
        }
        DiagFrameGuard diag_method(
            *this,
            to_diag_span(tree, m.syntax),
            "in member function '" + m.name + "'"
        );
        auto const                       m_function = m.function;
        bool const                       m_constant = m.constant || m.immediate;
        std::string const                m_name     = m.name;
        NodeId const                     m_body     = m.body;
        NodeId const                     m_syntax   = m.syntax;
        const CV                         m_cv       = m.cv;
        bool const                       m_explicit_object = m.explicit_object;
        Param const                      m_explicit_self   = m.explicit_self;
        auto                             m_decl            = m.declaration;
        std::map<NodeId, TypeId>         deduced_closure_cache;
        std::optional<ClosureCacheGuard> closure_cache_guard;
        {
            auto& init_sig = types_.get(m_decl.type);
            auto  comp     = tree.direct(m_body, "compound-statement");
            if (comp
                && types_.get(types_.remove_reference(init_sig.element)).kind
                       == TypeKind::Dependent)
            {
                closure_cache_guard.emplace(*this, deduced_closure_cache);
                auto tscope =
                    scopes_.create(tree.get(m_syntax).span.file, members);
                Builder                    tb(opt_.lowering);
                auto                       troot = tb.reg();
                std::vector<std::uint32_t> tpregs;
                for (auto p : init_sig.parameters)
                {
                    (void)p;
                    tpregs.push_back(tb.reg());
                }
                tb.parameters = std::uint32_t(tpregs.size() + 1);
                tb.object_scopes.emplace_back();
                auto tself = types_.qualify(type, m_cv);
                auto owner_members =
                    nominal_scopes_.contains(types_.get(type).entity)
                        ? nominal_scopes_.at(types_.get(type).entity)
                        : members;
                tb.this_object = project_object(tb, tself, troot);
                auto& tr       = *types_.record(type);
                for (std::size_t i = 0; i < tr.members.size(); ++i)
                {
                    auto syms =
                        scopes_.existing(owner_members, tr.members[i].name);
                    if (syms.size() == 1)
                    {
                        tb.member_objects.emplace(
                            syms.front(),
                            tb.objects.at(tb.this_object)
                                .children.at(tr.bases.size() + i)
                        );
                    }
                }
                for (std::size_t i = 0; i < m_decl.parameters.size(); ++i)
                {
                    auto p = m_decl.parameters[i];
                    if (!p.name_token)
                    {
                        continue;
                    }
                    auto pt  = types_.reference(p.type)
                                   ? p.type
                                   : types_.qualify(
                                         init_sig.parameters[i],
                                         types_.get(p.type).cv
                                     );
                    auto pid = scopes_.declare(
                        tscope,
                        {tree.identifier(p.name_token),
                         NameKind::Variable,
                         pt,
                         p.syntax,
                         tree.get(p.syntax).span.file,
                         tree.get(p.name_token).span.range.end()}
                    );
                    if (types_.reference(pt))
                    {
                        auto ref_t = types_.get(pt).element;
                        if (types_.record(ref_t))
                        {
                            tb.record_locals.emplace(
                                pid,
                                project_object(tb, ref_t, tpregs[i])
                            );
                        }
                        else
                        {
                            tb.reference_locals.emplace(pid, tpregs[i]);
                        }
                    }
                    else if (types_.record(pt))
                    {
                        auto dst = allocate_object(tb, pt);
                        tb.record_locals.emplace(pid, dst);
                        tb.object_scopes.back().emplace_back(dst, true);
                    }
                    else
                    {
                        tb.locals.emplace(pid, tpregs[i]);
                    }
                }
                FunctionContext tf{init_sig.element, tb, {}, m_constant};
                tf.deducing_return = true;
                tf.decltype_auto   = m_decl.decltype_auto;
                {
                    SuppressPublish sp_guard(*this);
                    statement(tree, comp, tscope, tf);
                }
                scopes_.close(tscope);
                TypeId cret = tf.deduced_return_type
                                  ? tf.deduced_return_type
                                  : types_.builtin(Builtin::Void);
                m_decl.type = types_.function(
                    cret,
                    init_sig.parameters,
                    init_sig.variadic,
                    init_sig.noexcept_
                );
                if (auto mit = record_methods_.find(types_.get(type).entity);
                    mit != record_methods_.end())
                {
                    for (auto& rm : mit->second)
                    {
                        if (rm.function == m_function)
                        {
                            rm.declaration.type = m_decl.type;
                            break;
                        }
                    }
                }
            }
        }
        auto    scope = scopes_.create(tree.get(m_syntax).span.file, members);
        Builder b(opt_.lowering);
        b.runtime_body = !comptime_type(type);
        auto&   sig      = types_.get(m_decl.type);
        bool    has_sret = !types_.reference(sig.element)
                           && types_.get(sig.element).kind == TypeKind::Record;
        auto    root     = b.reg();
        std::vector<std::uint32_t> param_regs;
        for (auto p : sig.parameters)
        {
            (void)p;
            param_regs.push_back(b.reg());
        }
        std::uint32_t sret_reg = has_sret ? b.reg() : vm::invalid;
        b.parameters =
            std::uint32_t(param_regs.size() + 1 + (has_sret ? 1u : 0u));
        b.object_scopes.emplace_back();
        PackBindings method_enclosing_packs(*this);
        bind_enclosing_packs(members, method_enclosing_packs);
        auto self = types_.qualify(type, m_cv);
        {
            std::vector<TypeId> ps{types_.pointer(self)};
            for (auto p : sig.parameters)
            {
                ps.push_back(
                    types_.get(p).kind == TypeKind::Record ? types_.pointer(p)
                                                           : p
                );
            }
            if (has_sret)
            {
                ps.push_back(types_.pointer(sig.element));
            }
            function_params_[m_function] = std::move(ps);
            function_returns_[m_function] =
                has_sret ? types_.builtin(Builtin::Void) : sig.element;
        }

        struct FriendGuard
        {
            Session& s;
            TypeId   old;

            ~FriendGuard()
            {
                s.active_friend_owner_ = old;
            }
        } fguard{*this, active_friend_owner_};

        if (m_explicit_object)
        {
            active_friend_owner_ = type;
            if (m_explicit_self.name_token)
            {
                auto sid = scopes_.declare(
                    scope,
                    {tree.identifier(m_explicit_self.name_token),
                     NameKind::Variable,
                     m_explicit_self.type,
                     m_explicit_self.syntax,
                     tree.get(m_explicit_self.syntax).span.file,
                     tree.get(m_explicit_self.name_token).span.range.end()}
                );
                b.record_locals.emplace(sid, project_object(b, self, root));
                publish_type(m_explicit_self.syntax, m_explicit_self.type);
                publish_type(m_explicit_self.name_token, m_explicit_self.type);
            }
        }
        else
        {
            b.this_object = project_object(b, self, root);
            auto& r       = *types_.record(type);
            auto  owner_members =
                nominal_scopes_.contains(types_.get(type).entity)
                    ? nominal_scopes_.at(types_.get(type).entity)
                    : members;
            for (std::size_t i = 0; i < r.members.size(); ++i)
            {
                auto syms = scopes_.existing(owner_members, r.members[i].name);
                if (syms.size() == 1)
                {
                    b.member_objects.emplace(
                        syms.front(),
                        b.objects.at(b.this_object)
                            .children.at(r.bases.size() + i)
                    );
                }
            }
        }
        for (std::size_t i = 0; i < m_decl.parameters.size(); ++i)
        {
            auto p = m_decl.parameters[i];
            if (!p.name_token)
            {
                continue;
            }
            auto t =
                types_.reference(p.type)
                    ? p.type
                    : types_.qualify(sig.parameters[i], types_.get(p.type).cv);
            auto id = scopes_.declare(
                scope,
                {tree.identifier(p.name_token),
                 NameKind::Variable,
                 t,
                 p.syntax,
                 tree.get(p.syntax).span.file,
                 tree.get(p.name_token).span.range.end()}
            );
            auto reg = param_regs[i];
            if (types_.reference(t))
            {
                auto referent = types_.get(t).element;
                if (types_.record(referent))
                {
                    b.record_locals.emplace(
                        id,
                        project_object(b, referent, reg)
                    );
                }
                else
                {
                    b.reference_locals.emplace(id, reg);
                }
            }
            else if (types_.record(t))
            {
                auto source = project_object(b, t, reg);
                auto dest   = allocate_object(b, t);
                copy_initialize_aggregate(b, dest, source);
                b.record_locals.emplace(id, dest);
                b.object_scopes.back().emplace_back(dest, true);
            }
            else if (
                types_.arithmetic(t) || types_.get(t).kind == TypeKind::Pointer
                || types_.get(t).kind == TypeKind::Enum
            )
            {
                auto object  = allocate_object(b, t);
                auto address = b.objects.at(object).address;
                b.emit(
                    {.op  = vm::Op::Store,
                     .a   = address,
                     .b   = reg,
                     .aux = contains(types_.get(t).cv, CV::Volatile) ? 1u : 0u}
                );
                b.reference_locals.emplace(id, address);
                b.object_scopes.back().emplace_back(address);
            }
            else
            {
                b.locals.emplace(id, reg);
            }
            publish_type(p.syntax, t);
            publish_type(p.name_token, t);
        }
        RuntimePackGuard method_runtime_guard{*this};
        if (m_decl.expanded_pack)
        {
            auto p     = *m_decl.expanded_pack;
            auto first = std::ranges::find_if(
                m_decl.parameters,
                [&](auto& x)
                {
                    return x.syntax == p.syntax;
                }
            );
            auto     offset = std::size_t(first - m_decl.parameters.begin());
            SymbolId pack_symbol{};
            if (p.name_token)
            {
                auto tok    = tree.get(p.name_token);
                auto pname  = tree.identifier(p.name_token);
                pack_symbol = scopes_.declare(
                    scope,
                    {std::move(pname),
                     NameKind::Variable,
                     p.type,
                     annotation_node(p.syntax),
                     tok.span.file,
                     tok.span.range.end()}
                );
                method_runtime_guard.id = pack_symbol;
            }
            RuntimePack pack{
                &b,
                std::uint32_t(
                    offset < param_regs.size() ? param_regs[offset] : 0
                ),
                {}
            };
            for (std::size_t i = offset; i < m_decl.parameters.size(); ++i)
            {
                auto declared =
                    types_.reference(m_decl.parameters[i].type)
                        ? m_decl.parameters[i].type
                        : types_.qualify(
                              sig.parameters[i],
                              types_.get(m_decl.parameters[i].type).cv
                          );
                auto base = types_.remove_reference(declared);
                pack.types.push_back(base);
                auto preg = param_regs[i];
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
            }
            if (pack_symbol)
            {
                runtime_packs_.emplace(pack_symbol, std::move(pack));
            }
        }
        if (sig.noexcept_)
        {
            b.emit({.op = vm::Op::NoexceptBoundary});
        }
        FunctionContext ctx{sig.element, b, {}, m_constant};
        if (has_sret)
        {
            ctx.sret_object = project_object(b, sig.element, sret_reg);
        }
        if (auto comp = tree.direct(m_body, "compound-statement"))
        {
            statement(tree, comp, scope, ctx);
        }
        else if (m_name == "operator==" && param_regs.size() == 1)
        {
            auto rhs_obj = project_object(b, type, param_regs[0]);
            auto res     = b.reg();
            b.move(res, b.integer(Integer::truth(true)));
            auto&                      r = *types_.record(type);
            std::vector<std::uint32_t> fails;
            for (std::size_t bi = 0; bi < r.bases.size(); ++bi)
            {
                auto lhs_b = object_expr(
                    b,
                    b.objects.at(b.this_object).children.at(bi),
                    r.bases[bi].type
                );
                auto rhs_b = object_expr(
                    b,
                    b.objects.at(rhs_obj).children.at(bi),
                    r.bases[bi].type
                );
                if (has_method(r.bases[bi].type, "operator=="))
                {
                    auto eq_r = value_reg(
                        b,
                        invoke_method(
                            b,
                            lhs_b,
                            method_set(r.bases[bi].type, "operator=="),
                            std::span<EvalExpr const>(&rhs_b, 1)
                        )
                    );
                    auto br      = b.emit({.op = vm::Op::Branch, .a = eq_r});
                    b.code[br].b = b.pc();
                    fails.push_back(br);
                }
            }
            for (std::size_t i = 0; i < r.members.size(); ++i)
            {
                auto slot  = r.bases.size() + i;
                auto lhs_m = object_expr(
                    b,
                    b.objects.at(b.this_object).children.at(slot),
                    r.members[i].type
                );
                auto rhs_m = object_expr(
                    b,
                    b.objects.at(rhs_obj).children.at(slot),
                    r.members[i].type
                );
                std::uint32_t eq_r = vm::invalid;
                if (has_method(r.members[i].type, "operator=="))
                {
                    eq_r = value_reg(
                        b,
                        invoke_method(
                            b,
                            lhs_m,
                            method_set(r.members[i].type, "operator=="),
                            std::span<EvalExpr const>(&rhs_m, 1)
                        )
                    );
                }
                else if (
                    types_.arithmetic(r.members[i].type)
                    || types_.get(r.members[i].type).kind == TypeKind::Pointer
                    || types_.get(r.members[i].type).kind == TypeKind::Enum
                )
                {
                    eq_r = b.binary(
                        vm::Op::Eq,
                        value_reg(b, lhs_m),
                        value_reg(b, rhs_m)
                    );
                }
                if (eq_r != vm::invalid)
                {
                    auto br      = b.emit({.op = vm::Op::Branch, .a = eq_r});
                    b.code[br].b = b.pc();
                    fails.push_back(br);
                }
            }
            auto done = b.emit({.op = vm::Op::Jump});
            auto fl   = b.pc();
            b.move(res, b.integer(Integer::truth(false)));
            for (auto br : fails)
            {
                b.code[br].aux = fl;
            }
            b.code[done].aux = b.pc();
            cleanup(b, 0);
            b.object_scopes.pop_back();
            b.emit({.op = vm::Op::Return, .a = res});
            scopes_.close(scope);
            functions_[m_function] = std::move(b).finish(m_constant);
            ++stats_.functions;
            return;
        }
        else if (m_name == "operator=" && param_regs.size() == 1)
        {
            auto  rhs_obj = project_object(b, type, param_regs[0]);
            auto& r       = *types_.record(type);
            for (std::size_t ci = 0; ci < r.bases.size() + r.members.size();
                 ++ci)
            {
                copy_object(
                    b,
                    b.objects.at(b.this_object).children.at(ci),
                    b.objects.at(rhs_obj).children.at(ci)
                );
            }
            if (has_sret)
            {
                copy_initialize_aggregate(b, ctx.sret_object, b.this_object);
                cleanup(b, 0);
                b.object_scopes.pop_back();
                b.emit({.op = vm::Op::ReturnVoid});
            }
            else
            {
                cleanup(b, 0);
                b.object_scopes.pop_back();
                b.emit({.op = vm::Op::Return, .a = root});
            }
            scopes_.close(scope);
            functions_[m_function] = std::move(b).finish(m_constant);
            ++stats_.functions;
            return;
        }
        else if (
            (m_name == "operator++" || m_name == "operator--")
            && param_regs.size() == 1
        )
        {
            if (has_sret)
            {
                copy_initialize_aggregate(b, ctx.sret_object, b.this_object);
            }
            auto mset = method_set(type, m_name);
            mset.methods.erase(
                std::remove_if(
                    mset.methods.begin(),
                    mset.methods.end(),
                    [](Method const* cand)
                    {
                        return !cand->declaration.parameters.empty()
                               || cand->deleted;
                    }
                ),
                mset.methods.end()
            );
            if (mset.methods.empty()
                && graph_->profile().version == ast::LanguageVersion::Cpp29Draft)
            {
                fail(Error::Deleted, "defaulted postfix operator needs a usable prefix operator");
            }
            if (!mset.methods.empty())
            {
                auto lhs =
                    object_expr(b, b.this_object, type, Category::LValue);
                (void)invoke_method(b, lhs, mset, {});
            }
            cleanup(b, 0);
            b.object_scopes.pop_back();
            if (has_sret || types_.is_void(sig.element))
            {
                b.emit({.op = vm::Op::ReturnVoid});
            }
            else
            {
                b.emit({.op = vm::Op::Return, .a = root});
            }
            scopes_.close(scope);
            functions_[m_function] = std::move(b).finish(m_constant);
            ++stats_.functions;
            return;
        }
        cleanup(b, 0);
        b.object_scopes.pop_back();
        if (types_.is_void(sig.element) || has_sret)
        {
            b.emit({.op = vm::Op::ReturnVoid});
        }
        else
        {
            b.emit({.op = vm::Op::NonConstant});
        }
        scopes_.close(scope);
        functions_[m_function] = std::move(b).finish(m_constant);
        ++stats_.functions;
    }

    std::uint64_t Session::explicit_alignment(
        Tree&   tree,
        NodeId  seq,
        ScopeId scope,
        bool*   packed
    )
    {
        std::uint64_t result = 0;
        if (!seq)
        {
            return result;
        }
        for (auto attr :
             tree.collect(seq, "attribute-specifier", opt_.max_region_nodes))
        {
            if (auto list = tree.direct(attr, "attribute-list"))
            {
                bool skip_non_layout = true;
                for (auto a :
                     tree.collect(list, "attribute", opt_.max_region_nodes))
                {
                    auto t  = tree.direct(a, "attribute-token");
                    auto ts = t ? tree.tokens(t, 4) : std::vector<NodeId>{};
                    if (ts.empty())
                    {
                        skip_non_layout = false;
                        break;
                    }
                    auto sp = tree.spelling(ts.back());
                    bool has_arg =
                        bool(tree.direct(a, "attribute-argument-clause"));
                    if (packed && !has_arg && sp == "packed" && ts.size() == 3
                        && tree.spelling(ts.front()) == "luna")
                    {
                        *packed = true;
                        continue;
                    }
                    bool is_nua = (sp == "no_unique_address" && !has_arg);
                    bool is_nonlayout =
                        (sp == "nodiscard" || sp == "deprecated"
                         || sp == "maybe_unused" || sp == "noreturn"
                         || sp == "fallthrough" || sp == "likely"
                         || sp == "unlikely" || sp == "carries_dependency"
                         || sp == "indeterminate" || sp == "luna_novtable"
                         || sp == "nextos_ray_export"
                         || sp == "luna_comptime" || sp == "luna_always_inline");
                    if (!is_nua && !is_nonlayout)
                    {
                        skip_non_layout = false;
                        break;
                    }
                }
                if (skip_non_layout)
                {
                    continue;
                }
            }
            if (tree.direct(attr, "annotation-list"))
            {
                continue;
            }
            auto a = tree.direct(attr, "alignment-specifier");
            if (!a)
            {
                fail(
                    Error::Unsupported,
                    "only alignment and no_unique_address attributes on "
                    "records and data members supported"
                );
            }
            for (auto token : tree.tokens(a, opt_.max_region_nodes))
            {
                if (tree.get(token).token == Token::Ellipsis)
                {
                    fail(
                        Error::Unsupported,
                        "alignment pack expansion not lowered"
                    );
                }
            }
            std::uint64_t value = 0;
            if (auto type = tree.direct(a, "nofun-type-id"))
            {
                auto et = type_id(tree, type, scope);
                for (auto it = et; types_.get(it).kind == TypeKind::Array;
                     it      = types_.get(it).element)
                {
                    (void)ensure_complete_record(it);
                }
                (void)ensure_complete_record(et);
                value = object_layout(types_, et).alignment;
            }
            else if (auto e = tree.direct(a, "constant-expression"))
            {
                auto v = constant_expression(tree, e, scope);
                if (v.negative())
                {
                    fail(Error::Type, "negative alignment");
                }
                value = v.bits;
            }
            else
            {
                fail(Error::Conflict, "missing alignment operand");
            }
            if (value && !std::has_single_bit(value))
            {
                fail(Error::Type, "alignment must be zero or a power of two");
            }
            if (value > types_.target().max_explicit_alignment)
            {
                fail(Error::Unsupported, "alignment outside target policy");
            }
            result = std::max(result, value);
        }
        return result;
    }

    void Session::declare_friends(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        TypeId  owner
    )
    {
        auto list = tree.direct(n, "friend-type-specifier-list");
        if (!list)
        {
            fail(Error::Conflict, "friend type list missing");
        }
        // The ellipsis belongs to the list production, not its type child.
        auto entries = argument_items(tree, list, "friend-type-specifier-list",
                                      "friend-type-specifier");
        for (auto [e, has_ell] : entries)
        {
            if (has_ell)
            {
                bool expanded = false;
                for (auto tok : tree.tokens(e, opt_.max_region_nodes))
                {
                    if (tree.get(tok).token != Token::Identifier)
                    {
                        continue;
                    }
                    auto found = lookup(
                        scope,
                        tree.identifier(tok),
                        tree.get(tok).span.range.begin
                    );
                    if (found.status == Status::Valid
                        && found.symbols.size() == 1)
                    {
                        auto pit = active_packs_.find(found.symbols.front());
                        if (pit != active_packs_.end())
                        {
                            for (auto& arg : pit->second)
                            {
                                if (arg.kind == templates::ArgKind::Type
                                    && types_.get(arg.type).kind
                                           == TypeKind::Record)
                                {
                                    record_friends_[types_.get(owner).entity]
                                        .insert(types_.get(arg.type).entity);
                                }
                            }
                            expanded = true;
                            break;
                        }
                    }
                }
                if (expanded)
                {
                    continue;
                }
                fail(Error::Unsupported, "friend type pack expansion");
            }
            auto k = tree.kids(e);
            if (k.size() != 1)
            {
                fail(Error::Conflict, "friend type shape");
            }
            auto core = k.front();
            if (tree.get(core).symbol == "elaborated-type-specifier")
            {
                auto ts = tree.tokens(core, 256);
                if (ts.size() != 2
                    || tree.get(ts[1]).token != Token::Identifier)
                {
                    fail(
                        Error::Unsupported,
                        "qualified or attributed elaborated friend"
                    );
                }
                auto fkey  = tree.spelling(ts[0]);
                auto found = lookup(
                    scope,
                    tree.identifier(ts[1]),
                    tree.get(ts[1]).span.range.begin
                );
                if (found.status != Status::Valid || found.symbols.size() != 1
                    || scopes_.get(found.symbols.front()).kind
                           != NameKind::Type)
                {
                    if (fkey == "class" || fkey == "struct" || fkey == "union")
                    {
                        auto ns_scope = scope;
                        while (scopes_.parent(ns_scope)
                               && !namespace_scopes_.contains(ns_scope))
                        {
                            ns_scope = scopes_.parent(ns_scope);
                        }
                        auto fwd = new_nominal(
                            tree,
                            core,
                            ts[1],
                            ns_scope,
                            TypeKind::Record
                        );
                        auto [ki, added] = record_keys_.try_emplace(
                            types_.get(fwd.type).entity,
                            fkey == "union"
                        );
                        if (ki->second != (fkey == "union"))
                        {
                            fail(Error::Type, "incompatible union/class key");
                        }
                        record_friends_[types_.get(owner).entity].insert(
                            types_.get(fwd.type).entity
                        );
                        publish_type(e, fwd.type);
                        continue;
                    }
                    fail(
                        Error::Unsupported,
                        "friend type must already be declared"
                    );
                }
            }
            auto spec = specifiers(tree, core, scope);
            if (spec.automatic || !spec.type || spec.constant || spec.immediate
                || spec.external || spec.static_ || spec.typedef_)
            {
                fail(Error::Type, "invalid friend type specifier");
            }
            auto& t = types_.get(spec.type);
            if (t.kind == TypeKind::Dependent)
            {
                fail(Error::Unsupported, "dependent friend type");
            }
            if (t.kind == TypeKind::Record)
            {
                record_friends_[types_.get(owner).entity].insert(t.entity);
            }
            publish_type(e, spec.type);
        }
    }

    TypeId Session::record_declaration(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        TypeId  predeclared,
        ScopeId predeclared_members
    )
    {
        Depth guard(*this);
        ++active_record_depth_;

        struct RecordDepthGuard
        {
            std::size_t& d;

            ~RecordDepthGuard()
            {
                --d;
            }
        } rdepth_guard{active_record_depth_};

        last_record_deferred_        = false;
        last_record_kept_inst_scope_ = false;
        auto head                    = tree.direct(n, "class-head");
        if (!head)
        {
            fail(Error::Conflict, "record head missing");
        }
        auto head_attr = tree.direct(head, "attribute-specifier-seq");
        if (head_attr)
        {
            auto flags = attributes(tree, head_attr, AttrPosition::Declaration, scope, true);
            auto& attr = type_attributes_[n];
            if (flags.ray_export && attr.ray_export)
                fail(Error::Type, "duplicate nextos_ray_export");
            attr.ray_export |= flags.ray_export;
            attr.comptime |= flags.comptime;
            attr.novtable |= flags.novtable;
            attr.always_inline |= flags.always_inline;
        }
        bool packed = false;
        auto record_alignment = explicit_alignment(tree, head_attr, scope, &packed);
        auto key              = tree.direct(head, "class-key");
        if (!key)
        {
            fail(Error::Conflict, "record key");
        }
        auto spelling = tree.single_spelling(key);
        bool is_union = spelling == "union";
        auto name     = tree.direct(head, "class-head-name");
        if (!name && !is_union)
        {
            fail(Error::Unsupported, "anonymous class injection");
        }
        NodeId token{};
        if (name)
        {
            if (auto sid = tree.direct(name, "simple-template-id"))
            {
                token =
                    tree.simple_identifier(tree.direct(sid, "template-name"));
            }
            else
            {
                token = tree.simple_identifier(name);
            }
        }
        DiagFrameGuard diag_frame(
            *this,
            to_diag_span(tree, n),
            token ? "in " + spelling + " '" + tree.identifier(token) + "'"
                  : "in unnamed " + spelling
        );
        Nominal decl =
            predeclared ? Nominal{predeclared, predeclared_members}
                        : new_nominal(tree, n, token, scope, TypeKind::Record);
        auto& canonical  = types_.get(decl.type);
        auto [ki, added] = record_keys_.try_emplace(canonical.entity, is_union);
        if (ki->second != is_union)
        {
            fail(Error::Type, "incompatible union/class key");
        }
        if (types_.record(decl.type))
        {
            fail(Error::Type, "duplicate record definition");
        }
        if (auto props = tree.direct(head, "class-property-specifier-seq"))
        {
            auto ts = tree.tokens(props, 16);
            if (ts.size() != 1 || tree.spelling(ts.front()) != "final")
            {
                fail(Error::Type, "duplicate or unsupported class property");
            }
            final_records_.insert(canonical.entity);
        }
        auto access = spelling == "class" ? Access::Private : Access::Public;
        std::vector<RecordMember>                       fields;
        std::vector<RecordBase>                         bases;
        std::vector<std::tuple<NodeId, NodeId, TypeId>> defaults;
        std::vector<SpecialSource>                      special;
        std::vector<std::tuple<NodeId, Access, NodeId>> methods;
        std::vector<NodeId>                             friend_defs;
        std::vector<NodeId>                             static_fn_defs;
        std::vector<std::pair<NodeId, NodeId>>          static_fn_decls;
        std::vector<TypeId>                             inherited_ctor_bases;
        if (token
            && scopes_.existing(decl.members, tree.identifier(token)).empty())
        {
            // Inject class name into its own member scope ([class.pre]/2).
            (void)scopes_.declare(
                decl.members,
                {tree.identifier(token),
                 NameKind::Type,
                 decl.type,
                 n,
                 tree.get(n).span.file,
                 0,
                 decl.members}
            );
        }
        active_record_member_scopes_[decl.members] = canonical.entity;
        if (auto clause = tree.direct(head, "base-clause"))
        {
            if (is_union)
            {
                fail(Error::Type, "union cannot derive");
            }
            auto list = tree.direct(clause, "base-specifier-list");
            if (!list)
            {
                fail(Error::Conflict, "base list missing");
            }
            auto add_base_entry = [&](NodeId entry, ScopeId bscope, bool publish_target = true)
            {
                if (tree.direct(entry, "attribute-specifier-seq"))
                {
                    fail(Error::Unsupported, "attributed base");
                }
                bool virtual_base = false;
                for (auto tok : tree.tokens(entry, 256))
                {
                    if (tree.get(tok).token == Token::KwVirtual)
                    {
                        virtual_base = true;
                    }
                }
                auto target = tree.direct(entry, "class-or-decltype");
                if (!target)
                {
                    fail(Error::Conflict, "missing base target");
                }
                TypeId base_type{};
                NodeId base_syntax{};
                if (auto comp = tree.direct(target, "computed-type-specifier"))
                {
                    auto sp = tree.direct(comp, "splice-type-specifier");
                    if (!sp)
                    {
                        fail(Error::Unsupported, "computed base type");
                    }
                    auto part = tree.direct(sp, "splice-specifier");
                    if (!part)
                    {
                        fail(Error::Conflict, "spliced base shape");
                    }
                    auto r = splice(tree, part, bscope);
                    if (r.kind != ReflectKind::Type
                        || types_.get(r.type).kind != TypeKind::Record)
                    {
                        fail(Error::Type, "spliced base must name a class");
                    }
                    base_type   = types_.unqualify(r.type);
                    base_syntax = types_.get(base_type).entity;
                }
                else if (
                    auto sids = tree.collect(
                        target,
                        "simple-template-id",
                        opt_.max_region_nodes
                    );
                    !sids.empty()
                )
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
                    NodeId qual = tree.direct(target, "nested-name-specifier");
                    base_type   = types_.unqualify(
                        instantiate_type(tree, outer_sid, bscope, qual)
                    );
                    if (types_.get(base_type).kind != TypeKind::Record)
                    {
                        fail(Error::Type, "template base must name a class");
                    }
                    base_syntax = types_.get(base_type).entity;
                }
                else
                {
                    auto  id   = unique_syntax(tree, target, bscope);
                    auto& base = scopes_.get(id);
                    if (base.kind != NameKind::Type)
                    {
                        fail(Error::Type, "base name must name a class");
                    }
                    base_type   = base.type;
                    base_syntax = base.syntax;
                }
                (void)ensure_complete_record(base_type);
                if (final_records_.contains(types_.get(base_type).entity))
                {
                    fail(Error::Type, "cannot derive from final class");
                }
                auto a = spelling == "class" ? Access::Private : Access::Public;
                if (auto as = tree.direct(entry, "access-specifier"))
                {
                    auto v = tree.single_spelling(as);
                    a      = v == "public"      ? Access::Public
                             : v == "protected" ? Access::Protected
                                                : Access::Private;
                }
                if (virtual_base && a != Access::Public)
                {
                    fail(Error::Unsupported, "nonpublic virtual base");
                }
                bases.push_back({base_type, entry, a, 0, virtual_base});
                record_scope_bases_[decl.members].push_back(base_type);
                if (publish_target)
                {
                    publish(
                        target,
                        st::Field(st::Facet::Binding),
                        st::Value::node(base_syntax)
                    );
                    publish_type(target, base_type);
                }
            };
            auto file      = tree.get(n).span.file;
            auto list_toks = tree.tokens(list, opt_.max_region_nodes);
            for (auto entry :
                 tree.collect(list, "base-specifier", opt_.max_region_nodes))
            {
                auto entry_end = tree.get(entry).span.range.end();
                auto next_tk   = std::ranges::find_if(
                    list_toks,
                    [&](NodeId tk)
                    {
                        return tree.get(tk).span.range.begin >= entry_end;
                    }
                );
                bool entry_is_pack =
                    (next_tk != list_toks.end()
                     && tree.get(*next_tk).token == Token::Ellipsis);
                if (entry_is_pack)
                {
                    std::vector<SymbolId> bpacks;
                    std::set<SymbolId>    bseen;
                    for (auto tk : tree.tokens(entry, opt_.max_region_nodes))
                    {
                        if (tree.get(tk).token != Token::Identifier)
                        {
                            continue;
                        }
                        auto r = lookup(
                            scope,
                            tree.identifier(tk),
                            tree.get(tk).span.range.begin
                        );
                        if (r.status == Status::Valid && r.symbols.size() == 1
                            && active_packs_.contains(r.symbols.front())
                            && bseen.insert(r.symbols.front()).second)
                        {
                            bpacks.push_back(r.symbols.front());
                        }
                    }
                    if (bpacks.empty())
                    {
                        fail(
                            Error::Type,
                            "base pack expansion contains no parameter packs"
                        );
                    }
                    std::size_t bcnt = pack_size(bpacks.front());
                    for (auto psym : bpacks)
                    {
                        if (pack_size(psym) != bcnt)
                        {
                            fail(
                                Error::Type,
                                "mismatched pack lengths in base-clause"
                            );
                        }
                    }
                    for (std::size_t bi = 0; bi < bcnt; ++bi)
                    {
                        auto step_scope = scopes_.create(file, scope);

                        struct CloseBStep
                        {
                            Scopes& s;
                            ScopeId id;

                            ~CloseBStep()
                            {
                                s.close(id);
                            }
                        } close_bstep{scopes_, step_scope};

                        BoundTypes bbound(*this);
                        for (auto psym : bpacks)
                        {
                            auto& pd  = scopes_.get(psym);
                            auto& arg = active_packs_.at(psym)[bi];
                            if (arg.kind == templates::ArgKind::Type)
                            {
                                bbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Type,
                                     arg.type,
                                     pd.syntax,
                                     file,
                                     0}
                                ));
                            }
                            else if (arg.kind == templates::ArgKind::Value)
                            {
                                bbound.add(scopes_.declare(
                                    step_scope,
                                    {pd.name,
                                     NameKind::Variable,
                                     types_.qualify(arg.type, CV::Const),
                                     pd.syntax,
                                     file,
                                     0,
                                     {},
                                     false,
                                     arg.value}
                                ));
                            }
                            else if (arg.kind == templates::ArgKind::Meta)
                            {
                                bbound.add(bind_reflection_nttp(
                                    step_scope,
                                    pd.name,
                                    pd.syntax,
                                    file,
                                    0,
                                    arg
                                ));
                            }
                        }
                        if (bi == 0)
                        {
                            add_base_entry(entry, step_scope, true);
                        }
                        else
                        {
                            SuppressPublish sp_guard(*this);
                            add_base_entry(entry, step_scope, false);
                        }
                    }
                }
                else
                {
                    add_base_entry(entry, scope);
                }
            }
        }

        if (auto spec = tree.direct(n, "member-specification"))
        {
            for (auto entry :
                 tree.collect(spec, "member-entry", opt_.max_region_nodes))
            {
                if (auto a = tree.direct(entry, "access-specifier"))
                {
                    auto v = tree.single_spelling(a);
                    access = v == "public"      ? Access::Public
                             : v == "protected" ? Access::Protected
                                                : Access::Private;
                    continue;
                }
                auto member = tree.direct(entry, "member-declaration");
                if (!member)
                {
                    fail(Error::Conflict, "missing member declaration");
                }
                if (auto fr = tree.direct(member, "friend-type-declaration"))
                {
                    declare_friends(tree, fr, decl.members, decl.type);
                    continue;
                }
                if (auto ud = tree.direct(member, "using-declaration"))
                {
                    auto uts = tree.tokens(ud, 64);
                    if (uts.size() >= 4
                        && tree.get(uts.back()).token == Token::Semicolon)
                    {
                        if (tree.get(uts[uts.size() - 2]).token
                            == Token::Identifier)
                        {
                            auto uname = tree.identifier(uts[uts.size() - 2]);
                            bool found_ctor_base = false;
                            for (auto& bs : bases)
                            {
                                if (reflection_identifier(
                                        {ReflectKind::Type, bs.type}
                                    )
                                    == uname)
                                {
                                    inherited_ctor_bases.push_back(bs.type);
                                    found_ctor_base = true;
                                    break;
                                }
                            }
                            if (!found_ctor_base)
                            {
                                analyze_declaration(tree, ud, decl.members);
                            }
                        }
                        else
                        {
                            std::size_t sr_idx = uts.size();
                            for (std::size_t ui = 0; ui + 1 < uts.size(); ++ui)
                            {
                                if (tree.get(uts[ui]).token
                                    == Token::ScopeResolution)
                                {
                                    sr_idx = ui;
                                }
                            }
                            if (sr_idx + 2 < uts.size()
                                && tree.get(uts[sr_idx + 1]).token
                                       == Token::KwOperator)
                            {
                                std::string mname = "operator";
                                for (std::size_t ui = sr_idx + 2;
                                     ui + 1 < uts.size();
                                     ++ui)
                                {
                                    mname += tree.spelling(uts[ui]);
                                }
                                bool found_op_base = false;
                                for (auto& bs : bases)
                                {
                                    if (!method_set(bs.type, mname)
                                             .methods.empty())
                                    {
                                        found_op_base = true;
                                        break;
                                    }
                                }
                                if (!found_op_base)
                                {
                                    analyze_declaration(tree, ud, decl.members);
                                }
                            }
                            else
                            {
                                analyze_declaration(tree, ud, decl.members);
                            }
                        }
                    }
                    continue;
                }
                if (auto sa = tree.direct(member, "static_assert-declaration"))
                {
                    static_assertion(tree, sa, decl.members);
                    continue;
                }
                if (auto st =
                        tree.direct(member, "standalone-type-declaration"))
                {
                    if (auto cs = tree.direct(st, "class-specifier"))
                    {
                        auto cs_head = tree.direct(cs, "class-head");
                        auto cs_name =
                            cs_head ? tree.direct(cs_head, "class-head-name")
                                    : NodeId{};
                        auto cs_key = cs_head
                                          ? tree.direct(cs_head, "class-key")
                                          : NodeId{};
                        if (!cs_name && cs_key
                            && tree.single_spelling(cs_key) == "union")
                        {
                            auto utype =
                                record_declaration(tree, cs, decl.members);
                            std::string aname =
                                "__anon_union_" + std::to_string(fields.size());
                            fields.push_back(
                                {aname, utype, cs, access, 0, 0, false}
                            );
                            if (auto* ur = types_.record(utype))
                            {
                                for (auto& um : ur->members)
                                {
                                    auto msym = scopes_.declare(
                                        decl.members,
                                        {um.name,
                                         NameKind::Variable,
                                         um.type,
                                         um.syntax,
                                         tree.get(cs).span.file,
                                         tree.get(cs).span.range.end()}
                                    );
                                    data_members_.insert(msym);
                                }
                            }
                            continue;
                        }
                        (void)record_declaration(tree, cs, decl.members);
                        continue;
                    }
                    if (auto es = tree.direct(st, "enum-specifier"))
                    {
                        (void)enum_declaration(tree, es, decl.members);
                        continue;
                    }
                }
                if (auto alias = tree.direct(member, "alias-declaration"))
                {
                    analyze_declaration(tree, alias, decl.members);
                    continue;
                }
                if (auto tmpl = tree.direct(member, "template-declaration"))
                {
                    analyze_declaration(tree, tmpl, decl.members);
                    continue;
                }
                if (auto f = tree.direct(member, "function-definition"))
                {
                    bool has_auto_param = false;
                    if (auto fdec = tree.direct(f, "declarator"))
                    {
                        for (auto pq :
                             tree.collect(fdec, "parameters-and-qualifiers", 4))
                        {
                            for (auto pd :
                                 tree.collect(pq, "parameter-declaration", 64))
                            {
                                if (auto psp =
                                        tree.direct(pd, "decl-specifier-seq"))
                                {
                                    for (auto pt : tree.tokens(psp, 16))
                                    {
                                        if (tree.get(pt).token == Token::KwAuto)
                                        {
                                            has_auto_param = true;
                                            break;
                                        }
                                    }
                                }
                                if (has_auto_param)
                                {
                                    break;
                                }
                            }
                            if (has_auto_param)
                            {
                                break;
                            }
                        }
                    }
                    if (has_auto_param)
                    {
                        continue;
                    }
                    bool is_friend = false, is_static_fn = false;
                    if (auto fsp = tree.direct(f, "decl-specifier-seq"))
                    {
                        for (auto t : tree.tokens(fsp, 256))
                        {
                            if (tree.get(t).token == Token::KwFriend)
                            {
                                is_friend = true;
                            }
                            if (tree.get(t).token == Token::KwStatic)
                            {
                                is_static_fn = true;
                            }
                        }
                    }
                    if (is_friend)
                    {
                        friend_defs.push_back(f);
                    }
                    else if (is_static_fn)
                    {
                        static_fn_defs.push_back(f);
                    }
                    else if (
                        token
                        && is_special_definition(
                            tree,
                            f,
                            tree.identifier(token)
                        )
                    )
                    {
                        special.push_back(special_source(
                            tree,
                            f,
                            tree.identifier(token),
                            access
                        ));
                    }
                    else
                    {
                        methods.emplace_back(f, access, NodeId{});
                    }
                    continue;
                }
                auto sp   = tree.direct(member, "decl-specifier-seq"),
                     list = tree.direct(member, "member-declarator-list");
                if (!sp && list)
                {
                    // Nodeclspec member function declaration (constructor /
                    // destructor / conversion operator).
                    bool is_virt = false, is_cexpr = false, is_expl = false;
                    for (auto kid : tree.kids(member))
                    {
                        auto q = tree.unwrap_optional(kid);
                        if (q == list)
                        {
                            break;
                        }
                        for (auto t : tree.tokens(q, 16))
                        {
                            auto tk = tree.get(t).token;
                            if (tk == Token::KwVirtual)
                            {
                                is_virt = true;
                            }
                            else if (tk == Token::KwConstexpr)
                            {
                                is_cexpr = true;
                            }
                            else if (tk == Token::KwExplicit)
                            {
                                is_expl = true;
                            }
                        }
                    }
                    auto entries = tree.collect(
                        list,
                        "member-declarator",
                        opt_.max_region_nodes
                    );
                    for (auto e : entries)
                    {
                        auto dec = tree.direct(e, "declarator");
                        if (!dec)
                        {
                            fail(
                                Error::Unsupported,
                                "nodeclspec member declarator"
                            );
                        }
                        auto convs =
                            tree.collect(dec, "conversion-function-id", 2);
                        if (!convs.empty())
                        {
                            methods.emplace_back(e, access, NodeId{});
                            continue;
                        }
                        auto names = tree.collect(
                            dec,
                            "declarator-id",
                            opt_.max_region_nodes
                        );
                        if (names.empty())
                        {
                            fail(Error::Type, "nodeclspec member missing name");
                        }
                        auto nt = tree.tokens(names.front(), 4);
                        bool is_dtor =
                            !nt.empty() && tree.spelling(nt.front()) == "~";
                        bool is_ctor =
                            token && nt.size() == 1
                            && tree.get(nt.front()).token == Token::Identifier
                            && tree.identifier(nt.front())
                                   == tree.identifier(token);
                        if (!is_ctor && !is_dtor)
                        {
                            fail(
                                Error::Type,
                                "nodeclspec member declaration must be "
                                "constructor, destructor, or conversion "
                                "function"
                            );
                        }
                        if (is_dtor)
                        {
                            auto old_dn      = destructor_name_;
                            destructor_name_ = nt.back();
                            Decl ndec;
                            try
                            {
                                ndec = declarator(
                                    tree,
                                    dec,
                                    types_.builtin(Builtin::Void),
                                    decl.members,
                                    false,
                                    false,
                                    true
                                );
                            }
                            catch (...)
                            {
                                destructor_name_ = old_dn;
                                throw;
                            }
                            destructor_name_ = old_dn;
                            if (!ndec.parameters.empty()
                                || types_.get(ndec.type).variadic)
                            {
                                fail(
                                    Error::Type,
                                    "destructor cannot have parameters"
                                );
                            }
                            special.push_back(
                                SpecialSource{
                                    e,
                                    dec,
                                    NodeId{},
                                    nt.back(),
                                    access,
                                    true,
                                    is_cexpr,
                                    SpecialBody::Compound,
                                    false,
                                    is_virt
                                }
                            );
                        }
                        else
                        {
                            special.push_back(
                                SpecialSource{
                                    e,
                                    dec,
                                    NodeId{},
                                    nt.back(),
                                    access,
                                    false,
                                    is_cexpr,
                                    SpecialBody::Compound,
                                    is_expl,
                                    false
                                }
                            );
                        }
                    }
                    continue;
                }
                if (!sp || !list)
                {
                    fail(
                        Error::Unsupported,
                        "non-data member declaration requires class semantic "
                        "rules"
                    );
                }
                auto member_attr =
                    tree.direct(member, "attribute-specifier-seq");
                bool member_nua = false;
                if (member_attr)
                {
                    for (auto aspec : tree.collect(
                             member_attr,
                             "attribute-specifier",
                             opt_.max_region_nodes
                         ))
                    {
                        if (auto alist = tree.direct(aspec, "attribute-list"))
                        {
                            for (auto a : tree.collect(
                                     alist,
                                     "attribute",
                                     opt_.max_region_nodes
                                 ))
                            {
                                if (auto t = tree.direct(a, "attribute-token"))
                                {
                                    auto ts = tree.tokens(t, 4);
                                    if (!ts.empty()
                                        && tree.spelling(ts.back())
                                               == "no_unique_address")
                                    {
                                        member_nua = true;
                                    }
                                }
                            }
                        }
                    }
                }
                auto entries = tree.collect(
                    list,
                    "member-declarator",
                    opt_.max_region_nodes
                );
                if (std::ranges::any_of(
                        entries,
                        [&](auto e)
                        {
                            return bool(tree.direct(e, "pure-specifier"));
                        }
                    ))
                {
                    if (entries.size() != 1
                        || !tree.direct(entries.front(), "pure-specifier")
                        || tree.direct(member, "attribute-specifier-seq"))
                    {
                        fail(
                            Error::Unsupported,
                            "mixed or attributed pure virtual declarations"
                        );
                    }
                    methods.emplace_back(entries.front(), access, sp);
                    continue;
                }
                if (entries.size() == 1
                    && !tree.collect(
                                entries.front(),
                                "parameters-and-qualifiers",
                                opt_.max_region_nodes
                    )
                            .empty()
                    && !tree.direct(
                        entries.front(),
                        "brace-or-equal-initializer"
                    ))
                {
                    bool is_fn_ptr_mem = false;
                    {
                        auto mts = tree.tokens(entries.front(), 64);
                        for (std::size_t mi = 0; mi + 1 < mts.size(); ++mi)
                        {
                            if (tree.get(mts[mi]).token == Token::Identifier)
                            {
                                break;
                            }
                            if (tree.get(mts[mi]).token == Token::LeftParen
                                && tree.get(mts[mi + 1]).token == Token::Star)
                            {
                                is_fn_ptr_mem = true;
                                break;
                            }
                        }
                    }
                    if (!is_fn_ptr_mem)
                    {
                        bool is_stat = false, is_virt = false, is_cexpr = false,
                             is_expl = false, is_fr = false;
                        for (auto t : tree.tokens(sp, 64))
                        {
                            auto tk = tree.get(t).token;
                            if (tk == Token::KwStatic)
                            {
                                is_stat = true;
                            }
                            else if (tk == Token::KwVirtual)
                            {
                                is_virt = true;
                            }
                            else if (tk == Token::KwConstexpr)
                            {
                                is_cexpr = true;
                            }
                            else if (tk == Token::KwExplicit)
                            {
                                is_expl = true;
                            }
                            else if (tk == Token::KwFriend)
                            {
                                is_fr = true;
                            }
                        }
                        if (is_fr)
                        {
                            auto mdec =
                                tree.direct(entries.front(), "declarator");
                            auto dnames = mdec ? tree.collect(
                                                     mdec,
                                                     "declarator-id",
                                                     opt_.max_region_nodes
                                                 )
                                               : std::vector<NodeId>{};
                            if (!dnames.empty())
                            {
                                std::string fname;
                                if (auto ops = tree.collect(
                                        dnames.front(),
                                        "operator-function-id",
                                        2
                                    );
                                    !ops.empty())
                                {
                                    auto ots = tree.tokens(ops.front(), 8);
                                    fname    = "operator";
                                    for (std::size_t oi = 1; oi < ots.size();
                                         ++oi)
                                    {
                                        fname += tree.spelling(ots[oi]);
                                    }
                                }
                                else
                                {
                                    auto dnt = tree.tokens(dnames.front(), 16);
                                    if (!dnt.empty()
                                        && tree.get(dnt.back()).token
                                               == Token::Identifier)
                                    {
                                        fname = tree.identifier(dnt.back());
                                    }
                                }
                                if (!fname.empty())
                                {
                                    ScopeId encl = scope;
                                    while (encl
                                           && !namespace_scopes_.contains(encl)
                                           && scopes_.parent(encl))
                                    {
                                        encl = scopes_.parent(encl);
                                    }
                                    record_friend_functions_
                                        [types_.get(decl.type).entity]
                                            .insert({encl, std::move(fname)});
                                }
                            }
                            continue;
                        }
                        if (!is_stat && token)
                        {
                            auto mdec =
                                tree.direct(entries.front(), "declarator");
                            auto dnames = mdec ? tree.collect(
                                                     mdec,
                                                     "declarator-id",
                                                     opt_.max_region_nodes
                                                 )
                                               : std::vector<NodeId>{};
                            auto dnt    = !dnames.empty()
                                              ? tree.tokens(dnames.front(), 4)
                                              : std::vector<NodeId>{};
                            if (dnt.size() == 2
                                && tree.spelling(dnt.front()) == "~"
                                && tree.get(dnt.back()).token
                                       == Token::Identifier
                                && tree.identifier(dnt.back())
                                       == tree.identifier(token))
                            {
                                special.push_back(
                                    SpecialSource{
                                        entries.front(),
                                        mdec,
                                        NodeId{},
                                        dnt.back(),
                                        access,
                                        true,
                                        is_cexpr,
                                        SpecialBody::Compound,
                                        false,
                                        is_virt
                                    }
                                );
                                continue;
                            }
                            if (dnt.size() == 1
                                && tree.get(dnt.front()).token
                                       == Token::Identifier
                                && tree.identifier(dnt.front())
                                       == tree.identifier(token))
                            {
                                special.push_back(
                                    SpecialSource{
                                        entries.front(),
                                        mdec,
                                        NodeId{},
                                        dnt.back(),
                                        access,
                                        false,
                                        is_cexpr,
                                        SpecialBody::Compound,
                                        is_expl,
                                        false
                                    }
                                );
                                continue;
                            }
                        }
                        if (is_stat)
                        {
                            auto dec = tree.direct(entries.front(), "declarator");
                            for (auto pq : tree.collect(dec, "parameters-and-qualifiers", 1))
                                if (tree.direct(pq, "cv-qualifier-seq")
                                    || tree.direct(pq, "ref-qualifier"))
                                    fail(Error::Type, "static member function cannot have cv or ref qualifiers");
                            static_fn_decls.emplace_back(entries.front(), sp);
                        }
                        else
                        {
                            methods.emplace_back(entries.front(), access, sp);
                        }
                        continue;
                    }
                }
                auto member_alignment =
                    explicit_alignment(tree, member_attr, decl.members);
                auto specifiers_ = specifiers(tree, sp, decl.members);
                if (specifiers_.static_)
                {
                    for (auto item : entries)
                    {
                        auto d       = tree.direct(item, "declarator"),
                             initial = tree.direct(
                                 item,
                                 "brace-or-equal-initializer"
                             );
                        if (!d)
                        {
                            fail(
                                Error::Unsupported,
                                "static member declarator"
                            );
                        }
                        auto v =
                            declarator(tree, d, specifiers_.type, decl.members);
                        auto mtype = specifiers_.constant
                                         ? types_.qualify(v.type, CV::Const)
                                         : v.type;
                        std::optional<Integer> cval;
                        if (specifiers_.constant && initial)
                        {
                            auto iv = initializer_expression(tree, initial);
                            if (iv.expression && types_.representation(mtype))
                            {
                                if (types_.get(types_.unqualify(mtype)).kind
                                        == TypeKind::Enum
                                    && !types_.unscoped_enum(mtype))
                                {
                                    Builder cb(opt_.lowering);
                                    cb.immediate_context = true;
                                    FullExpression cf(*this, cb);
                                    auto           cx = expression(
                                        tree,
                                        iv.expression,
                                        decl.members,
                                        cb
                                    );
                                    auto cr = converted(
                                        cb,
                                        cx,
                                        types_.unqualify(mtype)
                                    );
                                    cf.finish();
                                    auto ev = evaluate(std::move(cb), cr);
                                    if (ev.status != Status::Valid)
                                    {
                                        fail(ev.error, ev.message.c_str());
                                    }
                                    auto* ev_i =
                                        std::get_if<Integer>(&ev.value);
                                    if (!ev_i)
                                    {
                                        fail(
                                            Error::Unsupported,
                                            "constant expression is not an "
                                            "integral value"
                                        );
                                    }
                                    auto rfmt = types_.representation(mtype);
                                    auto cv =
                                        rfmt ? ev_i->cast(rfmt->format) : *ev_i;
                                    publish_integer(iv.expression, cv);
                                    cval = cv;
                                }
                                else
                                {
                                    auto cv = constant_expression(
                                        tree,
                                        iv.expression,
                                        decl.members
                                    );
                                    auto fmt = types_.integral(mtype);
                                    if (fmt)
                                    {
                                        cv = cv.cast(fmt->format);
                                    }
                                    cval = cv;
                                }
                            }
                        }
                        auto sym = scopes_.declare(
                            decl.members,
                            {tree.identifier(v.name_token),
                             NameKind::Variable,
                             mtype,
                             item,
                             tree.get(item).span.file,
                             tree.get(item).span.range.end(),
                             {},
                             false,
                             cval}
                        );
                        static_data_members_.insert(sym);
                        if (!cval
                            && (specifiers_.inline_ || specifiers_.constant)
                            && initial)
                        {
                            // Allocate inline static / static constexpr
                            // non-scalar global storage
                            if (types_.get(mtype).kind != TypeKind::Record
                                || types_.record(mtype))
                            {
                                auto      lay = object_layout(types_, mtype);
                                GlobalVar gv;
                                gv.symbol = sym;
                                gv.name   = tree.identifier(v.name_token);
                                gv.type   = mtype;
                                gv.size   = lay.size;
                                gv.align  = std::uint32_t(
                                    std::max<std::uint64_t>(1, lay.alignment)
                                );
                                gv.read_only = specifiers_.constant;
                                gv.defined   = true;
                                gv.bytes.assign(std::size_t(lay.size), 0);
                                // Static constexpr arrays have no runtime
                                // initializer. Encode each integral element
                                // into the target data, leaving the tail zero.
                                auto Array = types_.get(mtype);
                                if (specifiers_.constant
                                    && Array.kind == TypeKind::Array
                                    && types_.integral(Array.element))
                                {
                                    auto Init = initializer_expression(tree, initial);
                                    if (Init.list)
                                    {
                                        auto Values = list_elements(tree, Init.expression);
                                        auto Width = object_layout(types_, Array.element).size;
                                        if (!Width || Width > 8 || Values.size() > lay.size / Width)
                                            fail(Error::Type, "invalid static array initializer");
                                        auto Format = types_.integral(Array.element)->format;
                                        std::size_t Offset = 0;
                                        for (auto Expr : Values)
                                        {
                                            auto Value = constant_expression(tree, Expr, decl.members);
                                            auto Bits = Value.cast(Format).bits;
                                            for (std::size_t I = 0; I < Width; ++I)
                                                gv.bytes[Offset++] = std::uint8_t(Bits >> (I * 8));
                                        }
                                    }
                                }
                                auto gid = std::uint32_t(globals_.size());
                                globals_.push_back(std::move(gv));
                                global_var_ids_.emplace(sym, gid);
                            }
                        }
                        publish_type(item, mtype);
                    }
                    continue;
                }
                if (specifiers_.constant
                    || specifiers_.immediate || specifiers_.constinit_
                    || specifiers_.typedef_ || specifiers_.external)
                {
                    fail(
                        Error::Unsupported,
                        "non-static data member specifier"
                    );
                }
                for (auto item : tree.collect(
                         list,
                         "member-declarator",
                         opt_.max_region_nodes
                     ))
                {
                    auto d = tree.direct(item, "declarator"),
                         initial =
                             tree.direct(item, "brace-or-equal-initializer");
                    auto bf_expr = tree.direct(item, "constant-expression");
                    if (bf_expr)
                    {
                        if (!types_.representation(specifiers_.type))
                        {
                            fail(
                                Error::Type,
                                "bit-field requires integral or enum type"
                            );
                        }
                        if (specifiers_.mutable_
                            && contains(
                                types_.get(specifiers_.type).cv,
                                CV::Const
                            ))
                        {
                            fail(
                                Error::Type,
                                "mutable cannot be applied to const member"
                            );
                        }
                        auto width_val =
                            constant_expression(tree, bf_expr, decl.members);
                        if (width_val.negative())
                        {
                            fail(Error::Type, "negative bit-field width");
                        }
                        NodeId bf_name{};
                        for (auto t : tree.tokens(item, 16))
                        {
                            if (tree.get(t).token == Token::Colon)
                            {
                                break;
                            }
                            if (tree.get(t).token == Token::Identifier)
                            {
                                bf_name = t;
                                break;
                            }
                        }
                        if (bf_name && width_val.bits == 0)
                            fail(Error::Type, "a zero-width bit-field must be unnamed");
                        if (!bf_name && width_val.bits != 0)
                        {
                            continue;
                        }
                        std::string field_name =
                            bf_name ? tree.identifier(bf_name)
                                    : ("__bf_" + std::to_string(fields.size()));
                        if (bf_name
                            && !scopes_.existing(decl.members, field_name)
                                    .empty())
                        {
                            fail(Error::Type, "duplicate non-static member");
                        }
                        auto point         = tree.get(item).span.range.end();
                        auto member_symbol = scopes_.declare(
                            decl.members,
                            {field_name,
                             NameKind::Variable,
                             specifiers_.type,
                             item,
                             tree.get(item).span.file,
                             point}
                        );
                        data_members_.insert(member_symbol);
                        reflected_fields_.emplace(
                            member_symbol,
                            ReflectedField{
                                decl.type,
                                access,
                                bool(initial),
                                specifiers_.mutable_,
                                true,
                                width_val.bits
                            }
                        );
                        reflected_record_order_[types_.get(decl.type).entity]
                            .push_back(member_symbol);
                        fields.push_back(
                            {field_name,
                             specifiers_.type,
                             item,
                             access,
                             0,
                             member_alignment,
                             member_nua,
                             true,
                             width_val.bits,
                             specifiers_.mutable_}
                        );
                        if (initial)
                        {
                            defaults
                                .emplace_back(item, initial, specifiers_.type);
                        }
                        publish_type(item, specifiers_.type);
                        if (bf_name)
                        {
                            publish_type(bf_name, specifiers_.type);
                            publish(
                                bf_name,
                                st::Field(st::Facet::Binding),
                                st::Value::node(item)
                            );
                        }
                        continue;
                    }
                    if (!d
                        || tree.kids(item).size()
                               != 1 + std::size_t(bool(initial)))
                    {
                        fail(
                            Error::Unsupported,
                            "bitfield or function specifier"
                        );
                    }
                    auto base = specifiers_.type;
                    if (specifiers_.automatic)
                    {
                        if (tree.collect(d, "trailing-return-type", 1).empty())
                            fail(Error::Type, "placeholder data member");
                        base = types_.qualify(
                            types_.nominal(TypeKind::Dependent, d),
                            specifiers_.cv
                        );
                    }
                    auto v = declarator(
                        tree, d, base, decl.members, specifiers_.automatic
                    );
                    if (!v.name_token
                        || types_.get(v.type).kind == TypeKind::Function)
                    {
                        fail(
                            Error::Unsupported,
                            "member function requires overload and this-object "
                            "rules"
                        );
                    }
                    if (specifiers_.mutable_
                        && (types_.reference(v.type)
                            || contains(types_.get(v.type).cv, CV::Const)))
                    {
                        fail(
                            Error::Type,
                            "mutable cannot be applied to const or reference "
                            "member"
                        );
                    }
                    auto field_type = v.type;
                    while (types_.get(field_type).kind == TypeKind::Array)
                    {
                        field_type = types_.get(field_type).element;
                    }
                    (void)ensure_complete_record(field_type);
                    if (abstract_record(field_type))
                    {
                        fail(Error::Type, "abstract class data member");
                    }
                    auto field_name = tree.identifier(v.name_token);
                    if (!scopes_.existing(decl.members, field_name).empty())
                    {
                        fail(Error::Type, "duplicate non-static member");
                    }
                    auto point         = tree.get(d).span.range.end();
                    auto member_symbol = scopes_.declare(
                        decl.members,
                        {field_name,
                         NameKind::Variable,
                         v.type,
                         item,
                         tree.get(item).span.file,
                         point}
                    );
                    data_members_.insert(member_symbol);
                    reflected_fields_.emplace(
                        member_symbol,
                        ReflectedField{
                            decl.type,
                            access,
                            bool(initial),
                            specifiers_.mutable_,
                            false,
                            0
                        }
                    );
                    reflected_record_order_[types_.get(decl.type).entity]
                        .push_back(member_symbol);
                    fields.push_back(
                        {field_name,
                         v.type,
                         item,
                         access,
                         0,
                         member_alignment,
                         member_nua,
                         false,
                         0,
                         specifiers_.mutable_}
                    );
                    if (initial)
                    {
                        defaults.emplace_back(item, initial, v.type);
                    }
                    publish_type(item, v.type);
                    publish_type(v.name_token, v.type);
                    publish(
                        v.name_token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(item)
                    );
                }
            }
        }
        std::erase_if(
            special,
            [&](SpecialSource const& sp)
            {
                if (auto req = tree.direct(sp.syntax, "requires-clause"))
                {
                    bool ok_req = false;
                    try
                    {
                        ok_req = satisfies_constraint(tree, req, decl.members);
                    }
                    catch (...)
                    {
                        ok_req = false;
                    }
                    return !ok_req;
                }
                return false;
            }
        );
        if (std::ranges::any_of(
                special,
                [&](SpecialSource const& sp)
                {
                    return sp.destructor
                           && bool(tree.direct(sp.syntax, "requires-clause"));
                }
            ))
        {
            std::erase_if(
                special,
                [&](SpecialSource const& sp)
                {
                    return sp.destructor
                           && !tree.direct(sp.syntax, "requires-clause");
                }
            );
        }
        if (predeclared)
        {
            auto is_incomplete = [&](TypeId t)
            {
                while (types_.get(t).kind == TypeKind::Array)
                {
                    t = types_.get(t).element;
                }
                return types_.get(t).kind == TypeKind::Record
                       && !types_.record(t);
            };
            bool has_incomplete = std::ranges::any_of(
                                      bases,
                                      [&](auto& b)
                                      {
                                          return is_incomplete(b.type);
                                      }
                                  )
                                  || std::ranges::any_of(
                                      fields,
                                      [&](auto& fm)
                                      {
                                          return is_incomplete(fm.type);
                                      }
                                  );
            if (has_incomplete)
            {
                reflected_record_order_.erase(canonical.entity);
                last_record_deferred_ = true;
                return decl.type;
            }
        }
        bool polymorphic = std::ranges::any_of(
            bases,
            [&](auto& b)
            {
                auto* r = types_.record(b.type);
                return r && r->traits.polymorphic;
            }
        );
        for (auto& sp : special)
        {
            if (sp.is_virtual)
            {
                polymorphic = true;
            }
        }
        for (auto [method, access_, declaration_spec] : methods)
        {
            (void)access_;
            if (auto sp_ = declaration_spec
                               ? declaration_spec
                               : tree.direct(method, "decl-specifier-seq"))
            {
                for (auto t : tree.tokens(sp_, 256))
                {
                    if (tree.get(t).token == Token::KwVirtual)
                    {
                        polymorphic = true;
                    }
                }
            }
        }
        if (token && head_attr)
        {
            auto ex = scopes_.existing(scope, tree.identifier(token));
            if (ex.size() == 1)
            {
                for (auto as : tree.collect(
                         head_attr,
                         "attribute-specifier",
                         opt_.max_region_nodes
                     ))
                {
                    if (auto nit = node_annotations_.find(as);
                        nit != node_annotations_.end())
                    {
                        for (auto& av : nit->second)
                        {
                            symbol_annotations_[ex[0]].push_back(av);
                        }
                    }
                }
            }
        }
        if (token && is_std_meta_intrinsic_scope(tree.get(n).span.file, scope))
        {
            auto tname = tree.identifier(token);
            if (tname == "access_context")
            {
                native_access_context_type_ = decl.type;
            }
            else if (tname == "member_offset")
            {
                native_member_offset_type_ = decl.type;
            }
            else if (tname == "info_span")
            {
                native_info_span_type_ = decl.type;
            }
            else if (tname == "data_member_options")
            {
                native_data_member_options_type_ = decl.type;
            }
        }
        RecordTraits traits{
            !inherited_ctor_bases.empty()
                || ast_ctor_templates_.contains(decl.members)
                || std::ranges::any_of(
                    special,
                    [](auto& x)
                    {
                        return !x.destructor;
                    }
                ),
            std::ranges::any_of(
                special,
                [](auto& x)
                {
                    return x.destructor;
                }
            ),
            !defaults.empty(),
            polymorphic,
            packed
        };
        auto& layout = types_.define_record(
            decl.type,
            is_union,
            std::move(fields),
            std::move(bases),
            traits,
            record_alignment
        );
        reflected_record_order_.try_emplace(types_.get(decl.type).entity);
        reflected_class_scopes_.emplace(decl.members, decl.type);
        if (!layout.virtual_bases.empty()
            && std::ranges::any_of(
                layout.bases,
                [](auto& b)
                {
                    return b.access != Access::Public;
                }
            ))
        {
            fail(
                Error::Unsupported,
                "virtual base special member or access context"
            );
        }
        auto const flags = type_attributes_.contains(n) ? type_attributes_.at(n) : AttrFlags{};
        if (flags.novtable && (layout.traits.polymorphic || !layout.virtual_bases.empty()))
            fail_diag(Error::Type, static_cast<std::uint32_t>(
                          diagnostics::ErrorCode::AttributeInvalidTarget),
                      "luna_novtable (virtual functions or virtual bases)", to_diag_span(tree, head));
        if (flags.comptime) preferred_types_.insert(types_.get(decl.type).entity);
        if (flags.strict || std::ranges::any_of(layout.members,
                [&](auto const& member) { return comptime_type(member.type); })
            || std::ranges::any_of(layout.bases,
                [&](auto const& base) { return comptime_type(base.type); }))
            comptime_types_.insert(types_.get(decl.type).entity);
        if (layout.traits.polymorphic)
        {
            polymorphic_types_.push_back(decl.type);
            virtual_dispatch_dirty_ = true;
        }
        std::set<NodeId> published_base_nodes;
        for (auto& base : layout.bases)
        {
            if (!published_base_nodes.insert(base.syntax).second)
            {
                continue;
            }
            if (layout.abi_known)
            {
                publish(base.syntax, BaseOffset, st::Value::u64(base.offset));
            }
            publish(
                base.syntax,
                BaseAccess,
                st::Value::u64(unsigned(base.access))
            );
        }
        for (auto& field : layout.members)
        {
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
        scopes_.complete_class(decl.members);
        record_operations_[canonical.entity];
        for (auto [item, initial, type] : defaults)
        {
            if (is_union || contains(types_.get(type).cv, CV::Volatile))
            {
                fail(
                    Error::Unsupported,
                    "default member initializer requires non-volatile "
                    "non-union field"
                );
            }
            auto init = initializer_expression(
                tree,
                initial,
                types_.get(type).kind == TypeKind::Record
            );
            auto value = init.expression;
            if (init.list)
            {
                auto items = list_elements(tree, value);
                if (items.size() > 1 && types_.get(type).kind != TypeKind::Array
                    && !types_.record(type))
                {
                    fail(Error::Type, "too many default member initializers");
                }
                if (items.empty())
                {
                    zero_default_members_.insert(item);
                    continue;
                }
                value = items.size() == 1 ? items.front() : NodeId{};
            }
            if (!value)
            {
                zero_default_members_.insert(item);
                continue;
            }
            if (types_.representation(type))
            {
                try
                {
                    Builder b(opt_.lowering);
                    b.immediate_context = true;
                    auto x = expression(tree, value, decl.members, b);
                    if (init.list)
                    {
                        check_narrowing(
                            tree,
                            value,
                            decl.members,
                            x.expr.type,
                            type
                        );
                    }
                    auto reg    = converted(b, x, type);
                    auto result = evaluate(std::move(b), reg);
                    if (result.status == Status::Valid)
                    {
                        if (auto val = std::get_if<Integer>(&result.value))
                        {
                            default_members_.emplace(item, *val);
                            continue;
                        }
                    }
                }
                catch (Failure const& e)
                {
                    // Evaluation can be deferred, but a narrowing conversion
                    // in a list initializer is ill-formed at the declaration.
                    if (init.list && e.code() == Error::Conversion) throw;
                }
                default_expr_members_.emplace(
                    item,
                    std::pair{initial, decl.members}
                );
                continue;
            }
            if (types_.floating(type))
            {
                try
                {
                    Builder b(opt_.lowering);
                    b.immediate_context = true;
                    auto x      = expression(tree, value, decl.members, b);
                    auto reg    = converted(b, x, type);
                    auto result = evaluate(std::move(b), reg);
                    if (result.status == Status::Valid)
                    {
                        if (auto val = std::get_if<Floating>(&result.value))
                        {
                            default_float_members_.emplace(item, *val);
                            continue;
                        }
                    }
                }
                catch (...)
                {}
                default_expr_members_.emplace(
                    item,
                    std::pair{initial, decl.members}
                );
                continue;
            }
            if (types_.get(type).kind == TypeKind::Pointer)
            {
                try
                {
                    Builder b(opt_.lowering);
                    b.immediate_context = true;
                    auto x = expression(tree, value, decl.members, b);
                    if (x.expr.null_constant || is_nullptr(types_, x.expr.type))
                    {
                        zero_default_members_.insert(item);
                        continue;
                    }
                }
                catch (...)
                {}
            }
            default_expr_members_.emplace(
                item,
                std::pair{initial, decl.members}
            );
        }
        for (auto& member : special)
        {
            member.constant |= prefer_constant(decl.type);
            register_special(tree, member, decl.type, decl.members);
        }
        for (auto btype : inherited_ctor_bases)
        {
            auto bit = record_operations_.find(types_.get(btype).entity);
            if (bit == record_operations_.end())
            {
                continue;
            }
            std::size_t base_idx = 0;
            for (std::size_t bi = 0; bi < layout.bases.size(); ++bi)
            {
                if (layout.bases[bi].type == btype)
                {
                    base_idx = bi;
                    break;
                }
            }
            auto& dops = record_operations_[canonical.entity];
            for (auto& bc : bit->second.constructors)
            {
                if (bc.copy || bc.move || bc.deleted())
                {
                    continue;
                }
                auto& bsig = types_.get(bc.signature);
                if (std::ranges::any_of(
                        dops.constructors,
                        [&](auto& c)
                        {
                            return types_.get(c.signature).parameters
                                   == bsig.parameters;
                        }
                    ))
                {
                    continue;
                }
                if (functions_.size() >= opt_.max_functions)
                {
                    fail(Error::Budget, "inherited ctor budget");
                }
                auto    fn_id = std::uint32_t(functions_.size());
                Builder fb(opt_.lowering);
                fb.this_object                     = fb.object(decl.type);
                fb.objects[fb.this_object].address = fb.reg();
                fb.object_scopes.emplace_back();
                std::vector<std::uint32_t> b_regs, f_regs, par_regs;
                for (auto& bs : layout.bases)
                {
                    (void)bs;
                    b_regs.push_back(fb.reg());
                }
                for (auto& fm : layout.members)
                {
                    (void)fm;
                    f_regs.push_back(fb.reg());
                }
                for (std::size_t pi = 0; pi < bsig.parameters.size(); ++pi)
                {
                    par_regs.push_back(fb.reg());
                }
                fb.parameters = std::uint32_t(
                    1 + b_regs.size() + f_regs.size() + par_regs.size()
                );
                std::vector<std::uint32_t> b_objs, f_objs;
                for (std::size_t bi = 0; bi < layout.bases.size(); ++bi)
                {
                    auto oid =
                        project_object(fb, layout.bases[bi].type, b_regs[bi]);
                    fb.objects[oid].is_base_subobject = true;
                    b_objs.push_back(oid);
                    fb.objects[fb.this_object].children.push_back(oid);
                }
                for (std::size_t fi = 0; fi < layout.members.size(); ++fi)
                {
                    auto oid =
                        project_object(fb, layout.members[fi].type, f_regs[fi]);
                    f_objs.push_back(oid);
                    fb.objects[fb.this_object].children.push_back(oid);
                }
                {
                    std::vector<TypeId> ps{types_.pointer(decl.type)};
                    for (auto& bs : layout.bases)
                    {
                        ps.push_back(types_.pointer(bs.type));
                    }
                    for (auto& fm : layout.members)
                    {
                        ps.push_back(types_.pointer(fm.type));
                    }
                    for (auto p : bsig.parameters)
                    {
                        ps.push_back(
                            types_.get(p).kind == TypeKind::Record
                                ? types_.pointer(p)
                                : p
                        );
                    }
                    function_params_[fn_id] = std::move(ps);
                }
                auto call_args = ctor_addresses(fb, b_objs[base_idx]);
                for (auto pr : par_regs)
                {
                    call_args.push_back(pr);
                }
                (void)hidden_call(fb, bc.function, call_args);
                for (std::size_t fi = 0; fi < f_objs.size(); ++fi)
                {
                    auto& fm = layout.members[fi];
                    if (auto def = default_members_.find(fm.syntax);
                        def != default_members_.end())
                    {
                        initialize_leaf(
                            fb,
                            f_objs[fi],
                            {{fm.type}, fb.integer(def->second)}
                        );
                    }
                    else if (
                        auto edef = default_expr_members_.find(fm.syntax);
                        edef != default_expr_members_.end()
                    )
                    {
                        auto di = initializer_expression(
                            tree,
                            edef->second.first,
                            types_.get(fm.type).kind == TypeKind::Record
                        );
                        initialize_object(
                            tree,
                            f_objs[fi],
                            di,
                            edef->second.second,
                            fb
                        );
                    }
                    else if (zero_default_members_.contains(fm.syntax))
                    {
                        initialize_object(
                            tree,
                            f_objs[fi],
                            {},
                            decl.members,
                            fb,
                            true
                        );
                    }
                }
                cleanup(fb, 0);
                fb.object_scopes.pop_back();
                fb.emit({.op = vm::Op::ReturnVoid});
                functions_.push_back(std::move(fb).finish(bc.constant));
                ++stats_.functions;
                dops.constructors.push_back(
                    {bc.signature,
                     fn_id,
                     Access::Public,
                     bc.syntax,
                     SpecialBody::Compound,
                     false,
                     false,
                     false,
                     bc.explicit_,
                     bc.constant}
                );
                if (auto dit = ctor_default_exprs_.find(bc.function);
                    dit != ctor_default_exprs_.end())
                {
                    ctor_default_exprs_[fn_id] = dit->second;
                }
            }
        }
        for (auto [method, access, declaration_spec] : methods)
        {
            register_method(
                tree,
                method,
                decl.type,
                decl.members,
                access,
                declaration_spec
            );
        }

        struct PendingStaticFn
        {
            NodeId node;
            Decl   dec;
            Spec   spec;
            NodeId body;
        };

        std::vector<PendingStaticFn> pending_static_fns;
        if (!static_fn_defs.empty() || !static_fn_decls.empty())
        {
            scopes_.set_allow_late_decl(decl.members, true);

            struct LateDeclGuard
            {
                Scopes& sc;
                ScopeId id;

                ~LateDeclGuard()
                {
                    sc.set_allow_late_decl(id, false);
                }
            } lguard{scopes_, decl.members};

            for (auto [sfd, sfd_sp] : static_fn_decls)
            {
                auto sfd_dec = tree.direct(sfd, "declarator");
                if (!sfd_sp || !sfd_dec)
                {
                    continue;
                }
                auto sfd_spec    = specifiers(tree, sfd_sp, decl.members, true);
                sfd_spec.prefer_constant |= flags.comptime;
                sfd_spec.always_inline |= flags.always_inline;
                bool auto_return = sfd_spec.automatic;
                if (sfd_spec.automatic)
                {
                    sfd_spec.type = types_.qualify(
                        types_.nominal(TypeKind::Dependent, sfd),
                        sfd_spec.cv
                    );
                    sfd_spec.automatic = false;
                }
                auto sfd_d = declarator(
                    tree,
                    sfd_dec,
                    sfd_spec.type,
                    decl.members,
                    auto_return,
                    false,
                    true
                );
                (void)function(
                    tree,
                    sfd,
                    sfd_d,
                    sfd_spec,
                    NodeId{},
                    decl.members
                );
            }
            for (auto sf : static_fn_defs)
            {
                auto sf_sp   = tree.direct(sf, "decl-specifier-seq"),
                     sf_dec  = tree.direct(sf, "declarator"),
                     sf_body = tree.direct(sf, "function-body");
                if (!sf_sp || !sf_dec || !sf_body)
                {
                    continue;
                }
                auto sf_spec     = specifiers(tree, sf_sp, decl.members, true);
                auto sf_flags = attributes(tree, tree.direct(sf, "attribute-specifier-seq"),
                                           AttrPosition::Function, decl.members);
                sf_spec.prefer_constant |= sf_flags.comptime || flags.comptime;
                sf_spec.always_inline |= sf_flags.always_inline || flags.always_inline;
                bool auto_return = sf_spec.automatic;
                if (sf_spec.automatic)
                {
                    sf_spec.type = types_.qualify(
                        types_.nominal(TypeKind::Dependent, sf),
                        sf_spec.cv
                    );
                    sf_spec.automatic = false;
                }
                auto sf_d = declarator(
                    tree,
                    sf_dec,
                    sf_spec.type,
                    decl.members,
                    auto_return,
                    false,
                    true
                );
                (void)function(tree, sf, sf_d, sf_spec, NodeId{}, decl.members);
                for (auto& p : sf_d.parameters)
                {
                    p.default_expr = NodeId{};
                }
                pending_static_fns.push_back(
                    {sf, std::move(sf_d), sf_spec, sf_body}
                );
            }
        }
        if (!layout.virtual_bases.empty() && layout.traits.polymorphic)
        {
            walk_bases(
                decl.type,
                [&](TypeId owner, std::span<std::uint32_t const> path)
                {
                    if (auto it =
                            record_methods_.find(types_.get(owner).entity);
                        it != record_methods_.end())
                    {
                        for (auto& m : it->second)
                        {
                            if (m.dispatch != vm::invalid)
                            {
                                (void)final_override(decl.type, owner, m, path);
                            }
                        }
                    }
                },
                true
            );
        }
        if (active_record_depth_ == 1
            && (!pending_class_completions_.empty()
                || !deferred_class_bodies_.empty()))
        {
            flush_deferred_classes();
        }
        auto emit_one_friend = [&](NodeId hf)
        {
            DiagFrameGuard diag_friend(
                *this,
                to_diag_span(tree, hf),
                "in friend definition"
            );
            auto hf_sp   = tree.direct(hf, "decl-specifier-seq"),
                 hf_dec  = tree.direct(hf, "declarator"),
                 hf_body = tree.direct(hf, "function-body");
            if (!hf_sp || !hf_dec || !hf_body)
            {
                fail(Error::Unsupported, "hidden friend function shape");
            }
            auto hf_spec     = specifiers(tree, hf_sp, decl.members, true);
            bool auto_return = hf_spec.automatic;
            if (hf_spec.automatic)
            {
                hf_spec.type = types_.qualify(
                    types_.nominal(TypeKind::Dependent, hf),
                    hf_spec.cv
                );
                hf_spec.automatic = false;
            }
            auto hf_d = declarator(
                tree,
                hf_dec,
                hf_spec.type,
                decl.members,
                auto_return,
                false,
                true
            );
            auto hf_scope =
                scopes_.create(tree.get(hf).span.file, decl.members);

            struct FriendGuard
            {
                Session& s;
                TypeId   old;

                ~FriendGuard()
                {
                    s.active_friend_owner_ = old;
                }
            } fguard{*this, active_friend_owner_};

            active_friend_owner_ = decl.type;
            bool is_def_eq       = false;
            if (!tree.direct(hf_body, "compound-statement"))
            {
                auto bts = tree.tokens(hf_body, 4);
                is_def_eq =
                    (bts.size() == 3
                     && tree.get(bts[1]).token == Token::KwDefault);
            }
            try
            {
                if (is_def_eq)
                {
                    bool is_def_spaceship = false;
                    if (hf_d.name_token
                        && tree.get(hf_d.name_token).symbol
                               == "operator-function-id")
                    {
                        auto ots = tree.tokens(hf_d.name_token, 8);
                        is_def_spaceship =
                            (ots.size() >= 2 && tree.spelling(ots[1]) == "<=>");
                    }
                    auto& old_sig = types_.get(hf_d.type);
                    if (types_.get(types_.remove_reference(old_sig.element))
                            .kind
                        == TypeKind::Dependent)
                    {
                        TypeId ret_t = types_.builtin(Builtin::Bool);
                        if (is_def_spaceship)
                        {
                            ret_t = types_.builtin(Builtin::Int);
                            std::array<std::string, 2> so_names{
                                "std",
                                "strong_ordering"
                            };
                            auto sr = qualified_lookup(
                                decl.members,
                                so_names,
                                tree.get(hf).span.range.begin,
                                false
                            );
                            if (sr.status != Status::Valid
                                || sr.symbols.empty())
                            {
                                sr = qualified_lookup(
                                    decl.members,
                                    so_names,
                                    tree.get(hf).span.range.begin,
                                    true
                                );
                            }
                            if (sr.status == Status::Valid
                                && sr.symbols.size() == 1
                                && scopes_.get(sr.symbols.front()).kind
                                       == NameKind::Type
                                && types_
                                           .get(types_.unqualify(
                                               scopes_.get(sr.symbols.front())
                                                   .type
                                           ))
                                           .kind
                                       == TypeKind::Record)
                            {
                                ret_t = types_.unqualify(
                                    scopes_.get(sr.symbols.front()).type
                                );
                                (void)ensure_complete_record(ret_t);
                            }
                        }
                        hf_d.type = types_.function(
                            ret_t,
                            old_sig.parameters,
                            old_sig.variadic,
                            old_sig.noexcept_
                        );
                    }
                    Spec call_spec      = hf_spec;
                    call_spec.automatic = false;
                    auto sym =
                        function(tree, hf, hf_d, call_spec, NodeId{}, hf_scope);
                    auto  fid = function_ids_.at(sym);
                    auto& rr  = *types_.record(decl.type);
                    if (is_def_spaceship)
                    {
                        TypeId ret_t = types_.get(hf_d.type).element;
                        bool   sret_ord =
                            types_.get(ret_t).kind == TypeKind::Record;
                        if (sret_ord)
                        {
                            (void)ensure_complete_record(ret_t);
                        }
                        auto* ord_rec =
                            sret_ord ? types_.record(ret_t) : nullptr;
                        Builder fb(opt_.lowering);
                        fb.parameters = sret_ord ? 3u : 2u;
                        auto r0       = fb.reg();
                        auto r1       = fb.reg();
                        auto rsret    = sret_ord ? fb.reg() : vm::invalid;
                        fb.object_scopes.emplace_back();
                        function_params_[fid] =
                            sret_ord ? std::vector<TypeId>{types_.pointer(
                                                               decl.type
                                                           ),
                                                           types_.pointer(
                                                               decl.type
                                                           ),
                                                           types_.pointer(ret_t)}
                                     : std::vector<TypeId>{
                                           types_.pointer(decl.type),
                                           types_.pointer(decl.type)
                                       };
                        function_returns_[fid] =
                            sret_ord ? types_.builtin(Builtin::Void) : ret_t;
                        auto o0 = project_object(fb, decl.type, r0),
                             o1 = project_object(fb, decl.type, r1);
                        std::vector<std::uint32_t> less_brs, greater_brs;
                        for (std::size_t mi = 0; mi < rr.members.size(); ++mi)
                        {
                            auto slot = rr.bases.size() + mi;
                            auto lm   = object_expr(
                                fb,
                                fb.objects.at(o0).children.at(slot),
                                rr.members[mi].type
                            );
                            auto rm = object_expr(
                                fb,
                                fb.objects.at(o1).children.at(slot),
                                rr.members[mi].type
                            );
                            if (types_.arithmetic(rr.members[mi].type)
                                || types_.get(rr.members[mi].type).kind
                                       == TypeKind::Pointer
                                || types_.get(rr.members[mi].type).kind
                                       == TypeKind::Enum)
                            {
                                auto lv   = value_reg(fb, lm),
                                     rv   = value_reg(fb, rm);
                                auto lt_r = fb.binary(vm::Op::Lt, lv, rv);
                                auto lt_br =
                                    fb.emit({.op = vm::Op::Branch, .a = lt_r});
                                less_brs.push_back(lt_br);
                                fb.code[lt_br].aux = fb.pc();
                                auto gt_r = fb.binary(vm::Op::Gt, lv, rv);
                                auto gt_br =
                                    fb.emit({.op = vm::Op::Branch, .a = gt_r});
                                greater_brs.push_back(gt_br);
                                fb.code[gt_br].aux = fb.pc();
                            }
                        }
                        auto emit_ord = [&](std::int64_t val)
                        {
                            auto iv = fb.integer(
                                Integer::make(
                                    types_
                                        .integral(types_.builtin(Builtin::Int))
                                        ->format,
                                    std::uint64_t(val)
                                )
                            );
                            if (sret_ord && ord_rec
                                && !ord_rec->members.empty())
                            {
                                auto f0 =
                                    types_.unqualify(ord_rec->members[0].type);
                                auto pf = fb.reg();
                                fb.emit(
                                    {.op  = vm::Op::Project,
                                     .dst = pf,
                                     .a   = rsret,
                                     .aux = 0}
                                );
                                auto cv = types_.integral(f0)
                                              ? fb.cast(
                                                    iv,
                                                    types_.integral(f0)->format
                                                )
                                              : iv;
                                fb.emit(
                                    {.op = vm::Op::Store, .a = pf, .b = cv}
                                );
                                cleanup(fb, 0);
                                fb.emit({.op = vm::Op::ReturnVoid});
                            }
                            else
                            {
                                cleanup(fb, 0);
                                fb.emit({.op = vm::Op::Return, .a = iv});
                            }
                        };
                        emit_ord(0);
                        auto less_pc = fb.pc();
                        for (auto br : less_brs)
                        {
                            fb.code[br].b = less_pc;
                        }
                        emit_ord(-1);
                        auto greater_pc = fb.pc();
                        for (auto br : greater_brs)
                        {
                            fb.code[br].b = greater_pc;
                        }
                        emit_ord(1);
                        fb.object_scopes.pop_back();
                        functions_[fid] =
                            std::move(fb).finish(hf_spec.constant);
                        defined_functions_.insert(sym);
                        ++stats_.functions;
                    }
                    else
                    {
                        Builder fb(opt_.lowering);
                        fb.parameters = 2;
                        auto r0       = fb.reg();
                        auto r1       = fb.reg();
                        fb.object_scopes.emplace_back();
                        function_params_[fid] = {
                            types_.pointer(decl.type),
                            types_.pointer(decl.type)
                        };
                        function_returns_[fid] = types_.builtin(Builtin::Bool);
                        auto o0  = project_object(fb, decl.type, r0),
                             o1  = project_object(fb, decl.type, r1);
                        auto res = fb.reg();
                        fb.move(res, fb.integer(Integer::truth(true)));
                        std::vector<std::uint32_t> fails;
                        for (std::size_t mi = 0; mi < rr.members.size(); ++mi)
                        {
                            auto slot = rr.bases.size() + mi;
                            auto lm   = object_expr(
                                fb,
                                fb.objects.at(o0).children.at(slot),
                                rr.members[mi].type
                            );
                            auto rm = object_expr(
                                fb,
                                fb.objects.at(o1).children.at(slot),
                                rr.members[mi].type
                            );
                            std::uint32_t eq_r = vm::invalid;
                            if (has_method(rr.members[mi].type, "operator=="))
                            {
                                eq_r = value_reg(
                                    fb,
                                    invoke_method(
                                        fb,
                                        lm,
                                        method_set(
                                            rr.members[mi].type,
                                            "operator=="
                                        ),
                                        std::span<EvalExpr const>(&rm, 1)
                                    )
                                );
                            }
                            else if (
                                types_.arithmetic(rr.members[mi].type)
                                || types_.get(rr.members[mi].type).kind
                                       == TypeKind::Pointer
                                || types_.get(rr.members[mi].type).kind
                                       == TypeKind::Enum
                            )
                            {
                                eq_r = fb.binary(
                                    vm::Op::Eq,
                                    value_reg(fb, lm),
                                    value_reg(fb, rm)
                                );
                            }
                            if (eq_r != vm::invalid)
                            {
                                auto br =
                                    fb.emit({.op = vm::Op::Branch, .a = eq_r});
                                fb.code[br].b = fb.pc();
                                fails.push_back(br);
                            }
                        }
                        auto done = fb.emit({.op = vm::Op::Jump});
                        auto fl   = fb.pc();
                        fb.move(res, fb.integer(Integer::truth(false)));
                        for (auto br : fails)
                        {
                            fb.code[br].aux = fl;
                        }
                        fb.code[done].aux = fb.pc();
                        cleanup(fb, 0);
                        fb.object_scopes.pop_back();
                        fb.emit({.op = vm::Op::Return, .a = res});
                        functions_[fid] =
                            std::move(fb).finish(hf_spec.constant);
                        defined_functions_.insert(sym);
                        ++stats_.functions;
                    }
                }
                else
                {
                    function(tree, hf, hf_d, hf_spec, hf_body, hf_scope);
                }
            }
            catch (...)
            {
                scopes_.close(hf_scope);
                throw;
            }
            for (auto sym : scopes_.declarations(hf_scope))
            {
                hidden_friends_[{canonical.entity, scopes_.get(sym).name}]
                    .push_back(sym);
            }
            scopes_.close(hf_scope);
        };
        std::vector<NodeId> deferred_friends;
        for (auto hf : friend_defs)
        {
            bool any_friend_registered = false;
            try
            {
                emit_one_friend(hf);
                any_friend_registered = true;
            }
            catch (Failure const&)
            {
                if (!any_friend_registered)
                {
                    deferred_friends.push_back(hf);
                }
            }
        }
        std::vector<SpecialSource> failed_specials;
        std::vector<std::size_t>   failed_methods;
        for (auto& member : special)
        {
            auto sp_arity = std::uint32_t(
                1 + layout.bases.size() + layout.members.size()
                + types_.get(member.declaration.type).parameters.size()
            );
            if (predeclared || active_record_depth_ > 1)
            {
                try
                {
                    compile_special(tree, member, decl.type, decl.members);
                }
                catch (Failure const&)
                {
                    functions_[member.function] = {
                        std::max<std::uint32_t>(1, sp_arity),
                        sp_arity,
                        false,
                        {{.op = vm::Op::NonConstant}}
                    };
                    if (active_record_depth_ > 1)
                    {
                        failed_specials.push_back(member);
                    }
                }
            }
            else
            {
                compile_special(tree, member, decl.type, decl.members);
            }
        }
        if (auto it = record_methods_.find(canonical.entity);
            it != record_methods_.end())
        {
            std::size_t const initial_methods = it->second.size();
            for (std::size_t mi = 0; mi < initial_methods; ++mi)
            {
                auto& method = record_methods_.at(canonical.entity)[mi];
                // Member template instances have already been compiled in
                // their substitution scope. Replaying them in the class
                // scope loses pack bindings and overwrites valid bodies.
                if (method.from_template)
                {
                    continue;
                }
                auto  m_fn   = method.function;
                auto& msig   = types_.get(method.declaration.type);
                bool  msret =
                    !types_.reference(msig.element)
                    && types_.get(msig.element).kind == TypeKind::Record;
                auto m_arity = std::uint32_t(
                    1 + msig.parameters.size() + (msret ? 1u : 0u)
                );
                if (predeclared || active_record_depth_ > 1)
                {
                    try
                    {
                        compile_method(tree, method, decl.type, decl.members);
                    }
                    catch (Failure const&)
                    {
                        functions_[m_fn] = {
                            std::max<std::uint32_t>(1, m_arity),
                            m_arity,
                            false,
                            {{.op = vm::Op::NonConstant}}
                        };
                        if (active_record_depth_ > 1)
                        {
                            failed_methods.push_back(mi);
                        }
                    }
                }
                else
                {
                    compile_method(tree, method, decl.type, decl.members);
                }
            }
        }
        if ((predeclared || active_record_depth_ > 1)
            && (!failed_specials.empty() || !failed_methods.empty()))
        {
            DeferredClassBodies dcb{};
            dcb.type       = decl.type;
            dcb.members    = decl.members;
            dcb.inst_scope = predeclared ? active_ast_inst_scope_ : ScopeId{};
            dcb.file       = tree.get(n).span.file;
            dcb.origin     = n;
            if (annotation_)
            {
                dcb.parameter_names.assign(
                    annotation_->parameter_names.begin(),
                    annotation_->parameter_names.end()
                );
            }
            dcb.specials       = std::move(failed_specials);
            dcb.method_indices = std::move(failed_methods);
            deferred_class_bodies_.push_back(std::move(dcb));
            if (predeclared)
            {
                last_record_kept_inst_scope_ = true;
            }
        }
        {
            struct StaticAccessGuard
            {
                Session& s;
                TypeId   old;

                ~StaticAccessGuard()
                {
                    s.active_friend_owner_ = old;
                }
            } saguard{*this, active_friend_owner_};

            active_friend_owner_ = decl.type;
            for (auto& psf : pending_static_fns)
            {
                if (predeclared)
                {
                    try
                    {
                        (void)function(
                            tree,
                            psf.node,
                            std::move(psf.dec),
                            psf.spec,
                            psf.body,
                            decl.members
                        );
                    }
                    catch (Failure const&)
                    {}
                }
                else
                {
                    (void)function(
                        tree,
                        psf.node,
                        std::move(psf.dec),
                        psf.spec,
                        psf.body,
                        decl.members
                    );
                }
            }
        }
        for (auto hf : deferred_friends)
        {
            emit_one_friend(hf);
        }
        for (auto& member : special)
        {
            std::set<std::uint32_t> seen;
            auto                    f = member.function;
            for (;;)
            {
                if (!seen.insert(f).second)
                {
                    fail(
                        Error::Type,
                        "recursive constructor delegation (ill-formed, no "
                        "diagnostic required)"
                    );
                }
                auto edge = delegation_edges_.find(f);
                if (edge == delegation_edges_.end())
                {
                    break;
                }
                if (seen.size() > opt_.max_functions)
                {
                    fail(Error::Budget, "delegation graph budget");
                }
                f = edge->second;
            }
        }
        if (layout.abi_known)
        {
            publish(
                canonical.entity,
                RecordSize,
                st::Value::u64(layout.layout.size)
            );
            publish(
                canonical.entity,
                RecordAlignment,
                st::Value::u64(layout.layout.alignment)
            );
        }
        if (flags.always_inline || comptime_type(decl.type))
        {
            auto& selected = comptime_type(decl.type)
                ? compile_only_functions_ : required_inline_;
            if (auto it = record_methods_.find(canonical.entity); it != record_methods_.end())
                for (auto const& method : it->second)
                    selected.insert(method.function);
            if (auto it = record_operations_.find(canonical.entity); it != record_operations_.end())
            {
                for (auto const& ctor : it->second.constructors)
                    selected.insert(ctor.function);
                if (it->second.destructor)
                    selected.insert(it->second.destructor->function);
            }
        }
        publish_type(n, decl.type);
        scopes_.close(decl.members);
        return decl.type;
    }

    TypeId Session::enum_declaration(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    opaque
    )
    {
        Depth guard(*this);
        auto  head = opaque ? n : tree.direct(n, "enum-head");
        if (!head) fail(Error::Unsupported, "missing enum head");
        auto enum_flags = attributes(tree, tree.direct(head, "attribute-specifier-seq"),
                                     AttrPosition::Standalone, scope);
        if (enum_flags.novtable || enum_flags.always_inline)
            fail(Error::Type, "invalid Luna attribute for enum");
        auto key = tree.direct(head, "enum-key");
        if (!key)
        {
            fail(Error::Conflict, "missing enum key");
        }
        bool scoped = tree.tokens(key, 3).size() == 2;
        auto name   = tree.direct(head, "enum-head-name");
        auto token  = name ? tree.simple_identifier(name) : NodeId{};
        if (scoped && !token)
        {
            fail(Error::Type, "scoped enumeration requires a name");
        }
        auto base = tree.direct(head, "enum-base");
        if (opaque && !scoped && !base)
        {
            fail(
                Error::Type,
                "opaque unscoped enum requires an underlying type"
            );
        }
        TypeId underlying = types_.builtin(Builtin::Int);
        if (base)
        {
            auto spec = specifiers(
                tree,
                tree.direct(base, "type-specifier-seq"),
                scope
            );
            if (!types_.integral(spec.type) || spec.automatic || spec.constant
                || spec.immediate || spec.constinit_ || spec.typedef_
                || spec.external || spec.static_)
            {
                fail(Error::Type, "invalid enum underlying type");
            }
            underlying = types_.unqualify(spec.type);
        }
        auto decl = new_nominal(
            tree,
            n,
            token,
            scope,
            TypeKind::Enum,
            underlying,
            scoped
        );
        auto entity = types_.get(decl.type).entity;
        if (enum_flags.comptime) preferred_types_.insert(types_.get(decl.type).entity);
        if (opaque)
        {
            publish_type(n, decl.type);
            return decl.type;
        }
        if (enum_definitions_.contains(entity))
        {
            fail(Error::Type, "duplicate enum definition");
        }
        auto format      = types_.integral(underlying)->format;
        auto range_error = [&]()
        {
            fail(
                scoped || base ? Error::Type : Error::Unsupported,
                "enumerator requires a wider or different underlying type"
            );
        };
        std::optional<Integer>                   previous;
        std::vector<std::pair<SymbolId, NodeId>> values;
        if (auto list = tree.direct(n, "enumerator-list"))
        {
            for (auto item : tree.collect(
                     list,
                     "enumerator-definition",
                     opt_.max_region_nodes
                 ))
            {
                auto enumerator = tree.direct(item, "enumerator");
                if (!enumerator
                    || tree.direct(enumerator, "attribute-specifier-seq"))
                {
                    fail(Error::Unsupported, "enumerator attribute or shape");
                }
                auto    name_token = tree.simple_identifier(enumerator);
                auto    expr       = tree.direct(item, "constant-expression");
                Integer value;
                if (expr)
                {
                    auto v = constant_expression(tree, expr, decl.members);
                    value  = v.cast(format);
                    if (v.negative() != value.negative()
                        || v.magnitude() != value.magnitude())
                    {
                        range_error();
                    }
                }
                else if (previous)
                {
                    auto max = mask(format.width - (format.sign ? 1 : 0));
                    if (!previous->negative() && previous->bits == max)
                    {
                        range_error();
                    }
                    value = Integer::make(format, previous->bits + 1);
                }
                else
                {
                    value = Integer::make(format, 0);
                }
                previous   = value;
                auto point = tree.get(item).span.range.end();
                auto id    = scopes_.declare(
                    decl.members,
                    {tree.identifier(name_token),
                     NameKind::Enumerator,
                     underlying,
                     item,
                     tree.get(item).span.file,
                     point,
                     {},
                     false,
                     value}
                );
                if (!scoped)
                {
                    scopes_.inject(scope, id);
                }
                values.emplace_back(id, name_token);
                publish_integer(item, value);
            }
        }
        for (auto [id, tok] : values)
        {
            scopes_.finish_enumerator(id, decl.type);
            auto& d = scopes_.get(id);
            publish_type(d.syntax, decl.type);
            publish_type(tok, decl.type);
            publish(
                tok,
                st::Field(st::Facet::Binding),
                st::Value::node(d.syntax)
            );
        }
        scopes_.close(decl.members);
        enum_definitions_.insert(entity);
        auto& order = reflected_enum_order_[entity];
        for (auto [id, _] : values)
        {
            order.push_back(id);
        }
        publish_type(n, decl.type);
        return decl.type;
    }

    void Session::structured_binding(
        Tree&    tree,
        NodeId   n,
        NodeId   init,
        ScopeId  scope,
        Builder* body
    )
    {
        if (!init)
        {
            fail(Error::Unsupported, "structured binding requires initializer");
        }
        if (auto sb_attr = tree.direct(n, "attribute-specifier-seq"))
        {
            (void)attributes(tree, sb_attr, AttrPosition::Declaration, scope);
        }
        auto sp   = tree.direct(n, "decl-specifier-seq"),
             list = tree.direct(n, "sb-identifier-list"),
             ref  = tree.direct(n, "ref-qualifier");
        if (!sp || !list)
        {
            fail(Error::Conflict, "structured binding shape");
        }
        auto spec = specifiers(tree, sp, scope);
        if (!spec.automatic || (spec.constant && (body || ref)) || spec.immediate
            || spec.constinit_ || spec.typedef_ || spec.external || spec.static_
            || contains(spec.cv, CV::Volatile))
        {
            fail(
                Error::Unsupported,
                "structured binding requires nonvolatile auto"
            );
        }
        auto names = tree.collect(list, "sb-identifier", opt_.max_region_nodes);
        std::vector<NodeId>        tokens;
        std::set<std::string>      seen;
        std::optional<std::size_t> pack_idx;
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            auto name    = names[i];
            auto nm_attr = tree.direct(name, "attribute-specifier-seq");
            if (nm_attr)
            {
                (void)
                    attributes(tree, nm_attr, AttrPosition::Declaration, scope);
            }
            std::vector<NodeId> ts;
            for (auto tok : tree.tokens(name, 16))
            {
                if (nm_attr
                    && tree.get(tok).span.range.begin
                           >= tree.get(nm_attr).span.range.begin)
                {
                    break;
                }
                ts.push_back(tok);
            }
            NodeId id_tok{};
            if (ts.size() == 2 && tree.get(ts[0]).token == Token::Ellipsis
                && tree.get(ts[1]).token == Token::Identifier)
            {
                if (pack_idx)
                {
                    fail(
                        Error::Type,
                        "structured binding can have at most one pack"
                    );
                }
                pack_idx = i;
                id_tok   = ts[1];
            }
            else if (
                ts.size() == 1 && tree.get(ts[0]).token == Token::Identifier
            )
            {
                id_tok = ts[0];
            }
            else
            {
                fail(Error::Unsupported, "structured binding identifier shape");
            }
            auto spelling = tree.identifier(id_tok);
            check_template_shadow(spelling);
            if (spelling != "_"
                && (!seen.insert(spelling).second
                    || !scopes_.existing(scope, spelling).empty()))
            {
                fail(Error::Conflict, "duplicate structured binding name");
            }
            tokens.push_back(id_tok);
        }
        std::vector<SymbolId> bindings;
        for (std::size_t i = 0; i < tokens.size(); ++i)
        {
            auto token = tokens[i];
            auto placeholder =
                types_.nominal(TypeKind::Dependent, annotation_node(names[i]));
            bindings.push_back(scopes_.declare(
                scope,
                {tree.identifier(token),
                 NameKind::Variable,
                 placeholder,
                 annotation_node(names[i]),
                 tree.get(token).span.file,
                 tree.get(n).span.range.end()}
            ));
        }
        Builder        probe_b(opt_.lowering);
        auto&          b = body ? *body : probe_b;
        FullExpression full(*this, b);
        auto           initial = initializer_expression(tree, init);
        if (!initial.expression || initial.list)
        {
            fail(
                Error::Unsupported,
                "structured binding requires a single expression initializer"
            );
        }
        auto x     = expression(tree, initial.expression, scope, b);
        if (spec.constant)
        {
            if (!types_.record(x.expr.type))
                fail(Error::Unsupported, "constexpr binding requires a record initializer");
            if (x.symbol && global_var_ids_.contains(x.symbol)
                && !globals_.at(global_var_ids_.at(x.symbol)).read_only)
                fail(Error::NonConstant, "constexpr binding reads a mutable global");
            spec.cv = merge(spec.cv, CV::Const);
        }
        auto type  = x.expr.type;
        auto t     = types_.get(type);
        bool alias = bool(ref);
        auto q     = ref ? tree.single_spelling(ref) : std::string{};
        if (alias && (q != "&" && q != "&&"))
        {
            fail(Error::Conflict, "invalid structured binding qualifier");
        }
        if (alias && x.expr.category != Category::LValue)
        {
            fail(
                Error::Unsupported,
                "structured binding of temporary by reference"
            );
        }
        if (q == "&&" && spec.cv != CV::None)
        {
            fail(Error::Type, "cv-qualified auto&& cannot bind an lvalue");
        }
        std::size_t non_pack = tokens.size() - (pack_idx ? 1u : 0u);
        auto        count_ok = [&](std::size_t total)
        {
            return pack_idx ? total >= non_pack : total == tokens.size();
        };
        std::vector<EvalExpr>        elements;
        std::vector<GlobalSubobject> global_elems;
        std::vector<std::string>     elem_names;
        TypeId                       hidden{};
        if (t.kind == TypeKind::Array)
        {
            if (!t.extent || !count_ok(t.extent))
            {
                fail(Error::Type, "array structured binding count mismatch");
            }
            if (!types_.arithmetic(t.element)
                || contains(types_.get(t.element).cv, CV::Volatile)
                || x.expr.category != Category::LValue
                || (body && x.temporary_root != vm::invalid))
            {
                fail(
                    Error::Unsupported,
                    "structured binding requires an addressable arithmetic "
                    "array"
                );
            }
            auto element = types_.qualify(t.element, spec.cv);
            hidden       = types_.array(element, t.extent);
            if (!body)
            {
                if (!x.symbol || !global_var_ids_.contains(x.symbol))
                {
                    fail(
                        Error::Unsupported,
                        "global structured binding requires global array source"
                    );
                }
                auto          src_gid    = global_var_ids_.at(x.symbol);
                std::uint32_t target_gid = src_gid;
                if (!alias)
                {
                    auto      lay = object_layout(types_, hidden);
                    GlobalVar gv;
                    gv.name  = "__sb_" + std::to_string(globals_.size());
                    gv.type  = hidden;
                    gv.size  = lay.size;
                    gv.align = std::uint32_t(
                        std::max<std::uint64_t>(1, lay.alignment)
                    );
                    gv.read_only        = contains(spec.cv, CV::Const);
                    gv.internal_linkage = true;
                    gv.defined          = true;
                    if (globals_[src_gid].bytes.size() == lay.size)
                    {
                        gv.bytes  = globals_[src_gid].bytes;
                        gv.relocs = globals_[src_gid].relocs;
                    }
                    else
                    {
                        gv.bytes.assign(std::size_t(lay.size), 0);
                    }
                    target_gid = std::uint32_t(globals_.size());
                    globals_.push_back(std::move(gv));
                }
                for (std::size_t i = 0; i < t.extent; ++i)
                {
                    global_elems.push_back({target_gid, element, false, i});
                    elem_names.push_back("");
                }
            }
            else
            {
                auto source = value_reg(b, x);
                auto dest   = source;
                if (!alias)
                {
                    dest          = b.reg();
                    auto fmt      = types_.integral(element);
                    auto floating = types_.floating(element);
                    b.emit(
                        {.op  = floating ? vm::Op::LocalFloat : vm::Op::Local,
                         .dst = dest,
                         .a   = b.integer(
                             Integer::make({64, false, false}, t.extent)
                         ),
                         .aux    = floating ? float_width(element) : 0,
                         .format = fmt ? fmt->format : IntFormat{}}
                    );
                    b.object_scopes.back().emplace_back(dest);
                }
                for (std::size_t i = 0; i < t.extent; ++i)
                {
                    auto index =
                        b.integer(Integer::make({64, false, false}, i));
                    auto estr    = element_stride(element);
                    auto address = b.binary(vm::Op::Offset, dest, index, estr);
                    if (!alias)
                    {
                        auto src =
                            b.binary(vm::Op::Offset, source, index, estr);
                        auto value = b.reg();
                        b.emit({.op = vm::Op::Load, .dst = value, .a = src});
                        b.emit({.op = vm::Op::Store, .a = address, .b = value});
                    }
                    elements.push_back(
                        {{element, Category::LValue}, vm::invalid, {}, address}
                    );
                    elem_names.push_back("");
                }
            }
        }
        else if (auto r = types_.record(type))
        {
            if (r->is_union || !r->bases.empty() || !r->aggregate
                || r->traits.polymorphic || !count_ok(r->members.size()))
            {
                fail(
                    Error::Unsupported,
                    "structured binding requires a flat public aggregate and "
                    "matching count"
                );
            }
            for (auto& m : r->members)
            {
                if (m.access != Access::Public
                    || contains(types_.get(m.type).cv, CV::Volatile))
                {
                    fail(
                        Error::Unsupported,
                        "structured binding member requires public "
                        "non-volatile type"
                    );
                }
            }
            if (x.object == vm::invalid)
            {
                fail(
                    Error::Unsupported,
                    "structured binding needs projected record"
                );
            }
            hidden =
                types_.qualify(alias ? type : types_.unqualify(type), spec.cv);
            if (!body)
            {
                std::uint32_t target_gid = vm::invalid;
                if (alias)
                {
                    if (!x.symbol || !global_var_ids_.contains(x.symbol))
                    {
                        fail(
                            Error::Unsupported,
                            "global reference structured binding requires "
                            "global object source"
                        );
                    }
                    target_gid = global_var_ids_.at(x.symbol);
                }
                else
                {
                    auto      lay = object_layout(types_, hidden);
                    GlobalVar gv;
                    gv.name  = "__sb_" + std::to_string(globals_.size());
                    gv.type  = hidden;
                    gv.size  = lay.size;
                    gv.align = std::uint32_t(
                        std::max<std::uint64_t>(1, lay.alignment)
                    );
                    gv.read_only        = contains(spec.cv, CV::Const);
                    gv.internal_linkage = true;
                    gv.defined          = true;
                    gv.bytes.assign(std::size_t(lay.size), 0);
                    if (x.symbol && global_var_ids_.contains(x.symbol)
                        && globals_[global_var_ids_.at(x.symbol)].bytes.size()
                               == lay.size)
                    {
                        auto src_gid = global_var_ids_.at(x.symbol);
                        gv.bytes     = globals_[src_gid].bytes;
                        gv.relocs    = globals_[src_gid].relocs;
                    }
                    else
                    {
                        auto& children = b.objects.at(x.object).children;
                        for (std::size_t mi = 0;
                             mi < r->members.size() && mi < children.size();
                             ++mi)
                        {
                            auto& m = r->members[mi];
                            if (spec.constant && !types_.arithmetic(m.type)
                                && types_.get(m.type).kind != TypeKind::Enum)
                                fail(Error::Unsupported, "constexpr binding requires scalar members");
                            if (types_.arithmetic(m.type)
                                || types_.get(m.type).kind == TypeKind::Enum)
                            {
                                Builder mb = b;
                                auto    lv = mb.reg();
                                mb.emit(
                                    {.op  = vm::Op::Load,
                                     .dst = lv,
                                     .a   = mb.objects.at(children[mi]).address}
                                );
                                auto ev = evaluate(std::move(mb), lv);
                                if (spec.constant && ev.status != Status::Valid)
                                    fail(Error::NonConstant, "constexpr binding initializer is not constant");
                                if (ev.status == Status::Valid)
                                {
                                    std::uint64_t val = 0;
                                    std::uint32_t w   = 8;
                                    if (auto iv =
                                            std::get_if<Integer>(&ev.value))
                                    {
                                        val = iv->bits;
                                        auto fmt =
                                            types_.representation(m.type);
                                        w = fmt ? std::max(
                                                      1u,
                                                      (fmt->format.width + 7u)
                                                          / 8u
                                                  )
                                                : 8u;
                                    }
                                    else if (
                                        auto fv =
                                            std::get_if<Floating>(&ev.value)
                                    )
                                    {
                                        val = fv->bits;
                                        w   = fv->width == 32 ? 4u : 8u;
                                    }
                                    for (std::uint32_t bi = 0;
                                         bi < w
                                         && m.offset + bi < gv.bytes.size();
                                         ++bi)
                                    {
                                        gv.bytes[m.offset + bi] = std::uint8_t(
                                            (val >> (bi * 8u)) & 0xffu
                                        );
                                    }
                                }
                            }
                        }
                    }
                    target_gid = std::uint32_t(globals_.size());
                    globals_.push_back(std::move(gv));
                }
                for (std::size_t i = 0; i < r->members.size(); ++i)
                {
                    global_elems.push_back(
                        {target_gid,
                         types_.qualify(
                             r->members[i].type,
                             types_.get(hidden).cv
                         ),
                         true,
                         i}
                    );
                    elem_names.push_back(r->members[i].name);
                }
            }
            else
            {
                auto object = x.object;
                if (!alias)
                {
                    object = allocate_object(b, hidden);
                    copy_initialize_aggregate(b, object, x.object);
                    b.object_scopes.back().emplace_back(object, true);
                }
                for (std::size_t i = 0; i < r->members.size(); ++i)
                {
                    elements.push_back(object_expr(
                        b,
                        b.objects.at(object).children.at(i),
                        types_
                            .qualify(r->members[i].type, types_.get(hidden).cv)
                    ));
                    elem_names.push_back(r->members[i].name);
                }
            }
        }
        else
        {
            fail(
                Error::Unsupported,
                "tuple protocol structured binding not implemented"
            );
        }
        std::size_t total_elems = body ? elements.size() : global_elems.size();
        std::size_t pack_len    = pack_idx ? total_elems - non_pack : 0u;
        std::size_t elem_pos    = 0;
        for (std::size_t i = 0; i < tokens.size(); ++i)
        {
            auto token = tokens[i];
            auto sym   = bindings[i];
            if (pack_idx && i == *pack_idx)
            {
                if (!body)
                {
                    GlobalPack pack{};
                    for (std::size_t j = 0; j < pack_len; ++j)
                    {
                        auto& ge = global_elems[elem_pos];
                        pack.elements.push_back(ge);
                        pack.field_names.push_back(elem_names[elem_pos]);
                        ++elem_pos;
                        publish(
                            names[i],
                            PackElementType(std::uint32_t(j)),
                            st::Value::node(type_node(ge.type))
                        );
                    }
                    publish(names[i], PackLength, st::Value::u64(pack_len));
                    publish(
                        token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(names[i]))
                    );
                    global_packs_.emplace(sym, std::move(pack));
                }
                else
                {
                    RuntimePack pack{&b, 0, {}, {}, {}, {}};
                    for (std::size_t j = 0; j < pack_len; ++j)
                    {
                        auto& e = elements[elem_pos];
                        pack.types.push_back(e.expr.type);
                        pack.addresses.push_back(e.address);
                        pack.objects.push_back(e.object);
                        pack.field_names.push_back(elem_names[elem_pos]);
                        ++elem_pos;
                        publish(
                            names[i],
                            PackElementType(std::uint32_t(j)),
                            st::Value::node(type_node(e.expr.type))
                        );
                    }
                    publish(names[i], PackLength, st::Value::u64(pack_len));
                    publish(
                        token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(names[i]))
                    );
                    runtime_packs_.emplace(sym, std::move(pack));
                }
            }
            else
            {
                if (!body)
                {
                    auto& ge = global_elems[elem_pos++];
                    scopes_.deduced_type(sym, ge.type);
                    global_subobjects_.emplace(sym, ge);
                    publish_type(names[i], ge.type);
                    publish_type(token, ge.type);
                    publish(
                        token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(names[i]))
                    );
                }
                else
                {
                    auto& e = elements[elem_pos++];
                    scopes_.deduced_type(sym, e.expr.type);
                    if (types_.record(e.expr.type) && e.object != vm::invalid)
                    {
                        b.record_locals.emplace(sym, e.object);
                    }
                    else
                    {
                        b.reference_locals.emplace(sym, e.address);
                    }
                    publish_type(names[i], e.expr.type);
                    publish_type(token, e.expr.type);
                    publish(
                        token,
                        st::Field(st::Facet::Binding),
                        st::Value::node(annotation_node(names[i]))
                    );
                }
            }
        }
        publish_type(n, hidden);
        full.finish();
    }

    Session::AttrFlags Session::attributes(
        Tree&        tree,
        NodeId       seq,
        AttrPosition position,
        ScopeId      scope,
        bool         handles_alignment
    )
    {
        AttrFlags flags{};
        if (!seq)
        {
            return flags;
        }
        std::string likelihood;
        for (auto spec :
             tree.collect(seq, "attribute-specifier", opt_.max_region_nodes))
        {
            if (tree.direct(spec, "alignment-specifier"))
            {
                if (handles_alignment) continue; // validated by explicit_alignment
                fail(Error::Unsupported, "alignment attribute not lowered");
            }
            {
                auto ts = tree.tokens(spec, opt_.max_region_nodes);
                if (!ts.empty() && tree.spelling(ts.front()) == "__declspec")
                {
                    for (std::size_t ti = 1; ti < ts.size(); ++ti)
                    {
                        auto w = tree.spelling(ts[ti]);
                        if (w == "dllimport")
                        {
                            flags.dllimport = true;
                        }
                        else if (w == "dllexport")
                        {
                            flags.dllexport = true;
                        }
                    }
                    continue;
                }
            }
            if (auto annotations = tree.direct(spec, "annotation-list"))
            {
                if (position != AttrPosition::Declaration
                    && position != AttrPosition::Function)
                {
                    fail(
                        Error::Type,
                        "annotations require an entity declaration"
                    );
                }
                for (auto tok : tree.tokens(annotations, opt_.max_region_nodes))
                {
                    if (tree.get(tok).token == Token::Ellipsis)
                    {
                        fail(Error::Unsupported, "annotation pack expansion");
                    }
                }
                auto items = tree.collect(
                    annotations,
                    "annotation",
                    opt_.max_region_nodes
                );
                publish(
                    annotations,
                    AnnotationCount,
                    st::Value::u64(items.size())
                );
                for (std::size_t i = 0; i < items.size(); ++i)
                {
                    auto expr = tree.direct(items[i], "constant-expression");
                    if (!expr)
                    {
                        fail(Error::Conflict, "annotation expression missing");
                    }
                    auto arg = value_argument(tree, expr, scope);
                    if (arg.kind != templates::ArgKind::Value)
                    {
                        fail(Error::Unsupported, "non-integral annotation");
                    }
                    publish_type(items[i], arg.type);
                    publish_integer(items[i], arg.value);
                    publish(
                        annotations,
                        AnnotationItem(std::uint32_t(i)),
                        st::Value::node(annotation_node(items[i]))
                    );
                    node_annotations_[spec].emplace_back(
                        arg.type,
                        vm::Value{arg.value}
                    );
                }
                continue;
            }
            auto list = tree.direct(spec, "attribute-list");
            if (!list)
            {
                continue;
            }
            std::string prefix;
            if (auto p = tree.direct(spec, "attribute-using-prefix"))
            {
                auto ns = tree.direct(p, "attribute-namespace");
                if (!ns)
                {
                    fail(Error::Conflict, "missing attribute namespace");
                }
                prefix = tree.single_spelling(ns);
            }
            // A pack expansion is not an ordinary ignored vendor attribute.
            for (auto tok : tree.tokens(list, opt_.max_region_nodes))
            {
                if (tree.get(tok).token == Token::Ellipsis)
                {
                    fail(
                        Error::Unsupported,
                        "attribute pack expansion not lowered"
                    );
                }
            }
            std::set<std::string> seen;
            for (auto a :
                 tree.collect(list, "attribute", opt_.max_region_nodes))
            {
                auto t = tree.direct(a, "attribute-token");
                if (!t)
                {
                    fail(Error::Conflict, "attribute token missing");
                }
                auto        ts  = tree.tokens(t, 4);
                auto        arg = tree.direct(a, "attribute-argument-clause");
                std::string name;
                if (ts.size() == 1)
                {
                    name = tree.spelling(ts.front());
                }
                else if (
                    ts.size() == 3
                    && tree.get(ts[1]).token == Token::ScopeResolution
                )
                {
                    if (!prefix.empty())
                    {
                        fail(
                            Error::Type,
                            "scoped attribute after using-prefix"
                        );
                    }
                    continue;
                }
                else
                {
                    fail(Error::Unsupported, "attribute token shape");
                }
                if (!prefix.empty())
                {
                    continue;
                }
                if (name == "luna_msabi")
                {
                    if (arg || flags.msabi || position != AttrPosition::Function)
                        fail(Error::Type, "invalid luna_msabi target");
                    flags.msabi = true;
                    continue;
                }
                if (name == "nextos_ray_export")
                {
                    if (arg || flags.ray_export
                        || (position != AttrPosition::Standalone
                            && position != AttrPosition::Declaration
                            && position != AttrPosition::Function))
                        fail(Error::Type, "invalid nextos_ray_export target");
                    flags.ray_export = true;
                    continue;
                }
                if (name == "luna_comptime" || name == "luna_novtable"
                    || name == "luna_always_inline")
                {
                    bool& flag = name == "luna_comptime" ? flags.comptime
                        : name == "luna_novtable" ? flags.novtable : flags.always_inline;
                    using Code = diagnostics::ErrorCode;
                    if (arg || flag)
                        fail_diag(Error::Type, static_cast<std::uint32_t>(
                            arg ? Code::AttributeInvalidArgumentCount : Code::AttributeDuplicateAttribute),
                            name, to_diag_span(tree, a));
                    if (position != AttrPosition::Standalone && !handles_alignment
                        && !((position == AttrPosition::Function && name != "luna_novtable")
                        || (position == AttrPosition::Declaration && name == "luna_comptime")))
                        fail_diag(Error::Type, static_cast<std::uint32_t>(Code::AttributeInvalidTarget),
                                  name, to_diag_span(tree, a));
                    flag = true;
                    continue;
                }
                if (name == "maybe_unused" || name == "deprecated"
                    || name == "nodiscard" || name == "likely"
                    || name == "unlikely" || name == "fallthrough"
                    || name == "noreturn" || name == "assume"
                    || name == "carries_dependency" || name == "indeterminate")
                {
                    if (name != "assume" && !seen.insert(name).second)
                    {
                        fail(Error::Type, "duplicate standard attribute");
                    }
                    if (name == "likely" || name == "unlikely")
                    {
                        if (!likelihood.empty() && likelihood != name)
                        {
                            fail(
                                Error::Type,
                                "contradictory likelihood attributes"
                            );
                        }
                        likelihood = name;
                    }
                    bool permitted =
                        name == "maybe_unused" || name == "deprecated"
                            ? (position == AttrPosition::Declaration
                               || position == AttrPosition::Function)
                        : name == "nodiscard"
                            ? (position == AttrPosition::Function || handles_alignment)
                        : name == "noreturn"
                            ? (position == AttrPosition::Function)
                        : name == "carries_dependency"
                            ? (position == AttrPosition::Function
                               || position == AttrPosition::Declaration)
                        : name == "indeterminate"
                            ? (position == AttrPosition::Declaration)
                            : (position == AttrPosition::Statement);
                    if (!permitted)
                    {
                        fail(
                            Error::Unsupported,
                            "standard attribute not supported in this position"
                        );
                    }
                    if (name == "assume")
                    {
                        if (!arg
                            || tree.tokens(arg, opt_.max_region_nodes).size()
                                   < 3)
                        {
                            fail(
                                Error::Type,
                                "assume attribute requires an expression "
                                "argument"
                            );
                        }
                    }
                    else if (arg)
                    {
                        if (name != "deprecated" && name != "nodiscard")
                        {
                            fail(Error::Type, "unexpected attribute argument");
                        }
                        auto tokens = tree.tokens(arg, opt_.max_region_nodes);
                        if (tokens.size() != 3
                            || tree.get(tokens[1]).token
                                   != Token::StringLiteral)
                        {
                            fail(
                                Error::Unsupported,
                                "attribute message must be an ordinary string "
                                "literal"
                            );
                        }
                        (void)string_data(tree, tokens[1], true);
                    }
                }
                // Unknown attributes are intentionally ignored in this
                // implementation.
            }
        }
        return flags;
    }

    std::string Session::module_name(Tree& tree, NodeId node)
    {
        auto        tokens = tree.tokens(node, opt_.max_region_nodes);
        std::string result;
        bool        identifier = true;
        for (auto token : tokens)
        {
            if (identifier)
            {
                if (tree.get(token).token != Token::Identifier)
                {
                    fail(Error::Type, "invalid module name");
                }
                auto name = tree.identifier(token);
                if (name == "module" || name == "import" || name == "export")
                {
                    fail(Error::Type, "reserved module name component");
                }
                result += name;
            }
            else
            {
                auto sep = tree.get(token).token;
                if (sep != Token::Dot && sep != Token::Slash)
                {
                    fail(Error::Type, "invalid module name separator");
                }
                result += (sep == Token::Slash ? '/' : '.');
            }
            if (result.size() > opt_.scopes.name_length)
            {
                fail(Error::Budget, "module name budget");
            }
            identifier = !identifier;
        }
        if (identifier || result.empty())
        {
            fail(Error::Type, "empty or incomplete module name");
        }
        return result;
    }

    void Session::register_implicit_module_interface(
        FileId      file,
        std::string name
    )
    {
        auto it = files_.find(file);
        if (it == files_.end())
        {
            NodeId root{};
            try
            {
                root = graph_->syntax_root(file);
            }
            catch (...)
            {}
            auto scope = scopes_.create(file);
            if (root)
            {
                (void)scopes_.declare(
                    scope,
                    {"__builtin_va_list",
                     NameKind::Type,
                     types_.pointer(types_.builtin(Builtin::Char)),
                     root,
                     file,
                     0}
                );
            }
            it = files_.emplace(file, FileState{root, scope, scope}).first;
        }
        auto& f = it->second;
        if (f.module.declaration || (!f.module.global_fragment && f.next))
        {
            fail(Error::Type, "module declaration order");
        }
        if (name.empty())
        {
            fail(Error::Type, "empty implicit module name");
        }
        f.module.name           = std::move(name);
        f.module.interface_unit = true;
        f.module.implicit       = true;
        f.module.purview_begin  = 0;
    }

    void Session::module_header(Tree& tree, NodeId n, ScopeId scope)
    {
        auto  file = tree.get(n).span.file;
        auto& f    = files_.at(file);
        if (scope != f.file_scope || f.module.declaration
            || (!f.module.global_fragment && f.next))
        {
            fail(Error::Type, "module declaration order");
        }
        if (tree.direct(n, "attribute-specifier-seq"))
        {
            fail(Error::Unsupported, "module attributes not implemented");
        }
        auto name = tree.direct(n, "module-name");
        if (!name)
        {
            fail(Error::Conflict, "missing module name");
        }
        f.module.name = module_name(tree, name);
        if ((f.module.name == "std.meta" || f.module.name == "std")
            && opt_.filename.empty())
        {
            fail(Error::Type, "std and std.meta are reserved native modules");
        }
        if (auto partition = tree.direct(n, "module-partition"))
        {
            auto part = tree.direct(partition, "module-name");
            if (!part)
            {
                fail(Error::Conflict, "missing partition name");
            }
            f.module.partition = module_name(tree, part);
        }
        auto ts = tree.tokens(n, opt_.max_region_nodes);
        f.module.interface_unit =
            !ts.empty() && tree.get(ts.front()).token == Token::KwExport;
        f.module.implicit      = false;
        f.module.declaration   = n;
        f.module.purview_begin = tree.get(n).span.range.end();
        if (!f.module.interface_unit && f.module.partition.empty())
        {
            // Primary module implementation unit (`module M;`) implicitly
            // imports its primary interface (`export module M;`).
            FileState const* primary = nullptr;
            FileId           primary_file{};
            for (auto& [id, other] : files_)
            {
                if (id != file && other.module.is_named_module()
                    && other.module.interface_unit
                    && other.module.name == f.module.name
                    && other.module.partition.empty())
                {
                    primary      = &other;
                    primary_file = id;
                    break;
                }
            }
            if (!primary || !primary->closed || primary->blocked)
            {
                fail(
                    Error::Unsupported,
                    "implicit module import requires analyzed primary "
                    "module interface"
                );
            }
            for (auto sym : primary->module.exports)
            {
                import_module_symbol(scope, sym, tree.get(n).span.range.end());
            }
            f.module.imports.insert(primary_file);
        }
    }

    void Session::module_import(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    reexport
    )
    {
        auto  file = tree.get(n).span.file;
        auto& f    = files_.at(file);
        auto& m    = f.module;
        if (scope != f.file_scope || m.private_fragment || m.imports_closed
            || (m.global_fragment && !m.is_named_module()))
        {
            fail(Error::Type, "module import outside supported purview");
        }
        if (tree.direct(n, "attribute-specifier-seq"))
        {
            fail(Error::Unsupported, "module import attributes");
        }
        std::string name, partition;
        auto        named = tree.direct(n, "module-name"),
                    part  = tree.direct(n, "module-partition");
        if (named)
        {
            name = module_name(tree, named);
        }
        else if (part)
        {
            if (!m.is_named_module())
            {
                fail(
                    Error::Unsupported,
                    "module import requires cross-unit visibility: partition "
                    "outside named module"
                );
            }
            name      = m.name;
            partition = module_name(tree, tree.direct(part, "module-name"));
        }
        else
        {
            fail(Error::Conflict, "module import name missing");
        }
        if (name == m.name && partition == m.partition)
        {
            fail(Error::Type, "module self import");
        }
        FileState const* provider = nullptr;
        FileId           provider_file{};
        for (auto& [id, other] : files_)
        {
            if (id != file && other.module.is_named_module()
                && other.module.name == name
                && other.module.partition == partition)
            {
                if (provider)
                {
                    fail(Error::Unsupported, "duplicate module provider");
                }
                provider      = &other;
                provider_file = id;
            }
        }
        if (!provider)
        {
            if (name == "std")
            {
                if (!partition.empty() || reexport)
                {
                    fail(
                        Error::Unsupported,
                        "std partition or re-export not supported"
                    );
                }
                import_std(file, scope, n, tree.get(n).span.range.end());
                m.native_std = true;
                return;
            }
            if (name == "std.meta")
            {
                if (!partition.empty())
                {
                    fail(
                        Error::Unsupported,
                        "std.meta partition not supported"
                    );
                }
                import_std_meta(file, scope, n, tree.get(n).span.range.end());
                if (reexport)
                {
                    for (auto sym : scopes_.existing(scope, "std"))
                    {
                        m.exports.insert(sym);
                    }
                }
                m.native_meta = true;
                return;
            }
        }
        if (name == "std")
        {
            m.native_std = true;
        }
        if (name == "std.meta")
        {
            m.native_meta = true;
        }
        bool internal_partition = provider && !partition.empty()
                                  && !provider->module.interface_unit
                                  && m.is_named_module() && m.name == name;
        if (!provider || !provider->closed || provider->blocked
            || (!provider->module.interface_unit && !internal_partition))
        {
            fail(
                Error::Unsupported,
                "module import requires cross-unit visibility: analyze "
                "interface first"
            );
        }
        if (internal_partition && reexport)
        {
            fail(
                Error::Type,
                "cannot export-import an internal module partition"
            );
        }
        if (internal_partition)
        {
            // Internal partition shares module-linkage declarations with other
            // units of the same module.
            for (auto sym : scopes_.declarations(provider->file_scope))
            {
                auto& decl = scopes_.get(sym);
                if (decl.file != provider_file
                    || decl.point < provider->module.purview_begin)
                {
                    continue;
                }
                if (decl.kind == NameKind::Function
                    && function_internal_linkage_.contains(sym)
                    && function_internal_linkage_.at(sym))
                {
                    continue;
                }
                import_module_symbol(scope, sym, tree.get(n).span.range.end());
            }
        }
        else
        {
            for (auto sym : provider->module.exports)
            {
                import_module_symbol(scope, sym, tree.get(n).span.range.end());
            }
        }
        m.imports.insert(provider_file);
        if (reexport)
        {
            m.reexports.insert(provider_file);
            m.exports.insert(
                provider->module.exports.begin(),
                provider->module.exports.end()
            );
        }
        if (provider->module.declaration)
        {
            publish(
                n,
                st::Field(st::Facet::Binding),
                st::Value::node(provider->module.declaration)
            );
        }
    }

    void Session::module_fragment(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    private_
    )
    {
        auto& f = files_.at(tree.get(n).span.file);
        if (scope != f.file_scope)
        {
            fail(Error::Type, "module fragment outside file scope");
        }
        auto& m = f.module;
        if (private_)
        {
            if (!m.is_named_module() || !m.interface_unit
                || !m.partition.empty() || m.private_fragment)
            {
                fail(
                    Error::Type,
                    "private fragment requires primary module interface"
                );
            }
            m.private_fragment = true;
            m.private_begin    = tree.get(n).span.range.begin;
        }
        else
        {
            if (m.declaration || m.global_fragment || f.next)
            {
                fail(Error::Type, "global module fragment must be first");
            }
            m.global_fragment = true;
        }
    }

    void Session::export_functions(Tree& tree, NodeId n, ScopeId scope)
    {
        Depth d(*this);
        n            = unwrap_decl(tree, n);
        auto  kind   = tree.get(n).symbol;
        auto  file   = tree.get(n).span.file;
        auto& f      = files_.at(file);
        auto& module = f.module;
        if (kind == "declaration-seq")
        {
            for (auto child : tree.kids(n))
            {
                export_functions(tree, child, scope);
                scopes_.advance_chain(scope, tree.get(child).span.range.end());
            }
            return;
        }
        // Support exporting types (struct/class/enum/alias), variables,
        // namespaces, and functions.
        auto               before = scopes_.declarations(scope);
        std::set<SymbolId> before_set(before.begin(), before.end());
        if (kind == "function-definition" || kind == "simple-declaration")
        {
            if (auto sp = tree.direct(n, "decl-specifier-seq"))
            {
                for (auto token : tree.tokens(sp, opt_.max_region_nodes))
                {
                    if (tree.get(token).token == Token::KwStatic)
                    {
                        fail(
                            Error::Type,
                            kind == "function-definition"
                                ? "cannot export internal-linkage function"
                                : "cannot export internal-linkage declaration"
                        );
                    }
                }
            }
        }
        if (kind == "namespace-definition")
        {
            auto k = tree.kids(n);
            if (!k.empty()
                && tree.get(k.front()).symbol == "unnamed-namespace-definition")
            {
                fail(Error::Type, "cannot export unnamed namespace");
            }
        }
        struct RestoreExport
        {
            bool& state;
            bool saved;
            ~RestoreExport() { state = saved; }
        } restore{f.active_exported, f.active_exported};
        f.active_exported = true;
        analyze_declaration(tree, n, scope);
        auto after        = scopes_.declarations(scope);
        bool exported_any = false;
        for (auto sym : after)
        {
            if (before_set.contains(sym))
            {
                continue;
            }
            auto& decl = scopes_.get(sym);
            if (decl.file != file)
            {
                continue;
            }
            if (decl.kind == NameKind::Function
                && function_internal_linkage_.contains(sym)
                && function_internal_linkage_.at(sym))
            {
                fail(Error::Type, "cannot export internal-linkage function");
            }
            for (auto prior : scopes_.existing(scope, decl.name))
            {
                if (prior != sym
                    && scopes_.get(prior).point < module.purview_begin)
                {
                    fail(
                        Error::Unsupported,
                        "export redeclaration across global module fragment"
                    );
                }
            }
            module.exports.insert(sym);
            exported_any = true;
        }
        if (!exported_any)
        {
            // Check for exported re-opened namespace or redeclaration inside
            // purview.
            auto range = tree.get(n).span.range;
            for (auto sym : after)
            {
                auto& decl = scopes_.get(sym);
                if (decl.file == file && decl.point >= range.begin
                    && decl.point <= range.end())
                {
                    module.exports.insert(sym);
                    exported_any = true;
                }
            }
            if (!exported_any && kind == "namespace-definition")
            {
                std::optional<std::string> ns_head;
                auto                       kids = tree.kids(n);
                if (!kids.empty())
                {
                    for (auto c : tree.kids(kids.front()))
                    {
                        if (tree.get(c).leaf()
                            && tree.get(c).token == Token::LeftBrace)
                        {
                            break;
                        }
                        for (auto t : tree.tokens(c, 64))
                        {
                            if (tree.get(t).token == Token::Identifier)
                            {
                                ns_head = tree.identifier(t);
                                break;
                            }
                        }
                        if (ns_head)
                        {
                            break;
                        }
                    }
                }
                if (ns_head)
                {
                    for (auto sym : scopes_.existing(scope, *ns_head))
                    {
                        auto& decl = scopes_.get(sym);
                        if (decl.file == file
                            && decl.kind == NameKind::Namespace)
                        {
                            module.exports.insert(sym);
                            exported_any = true;
                        }
                    }
                }
            }
        }
        if (!exported_any)
        {
            fail(
                Error::Unsupported,
                "export declaration did not introduce an exportable entity"
            );
        }
    }

    bmi::Linkage Session::symbol_linkage(SymbolId sym) const
    {
        auto& d = scopes_.get(sym);
        if (d.kind == NameKind::Function
            && function_internal_linkage_.contains(sym)
            && function_internal_linkage_.at(sym))
        {
            return bmi::Linkage::Internal;
        }
        // Check unnamed namespace ancestry.
        for (auto s = d.declaring_scope; s; s = scopes_.parent(s))
        {
            for (auto& [_, un] : unnamed_namespaces_)
            {
                if (un == s)
                {
                    return bmi::Linkage::Internal;
                }
            }
        }
        if (auto fit = files_.find(d.file);
            fit != files_.end() && fit->second.module.is_named_module())
        {
            auto& m = fit->second.module;
            if (m.exports.contains(sym))
            {
                return bmi::Linkage::External;
            }
            if (d.point >= m.purview_begin)
            {
                return bmi::Linkage::Module;
            }
        }
        return bmi::Linkage::External;
    }

    bmi::Visibility Session::symbol_visibility(SymbolId sym) const
    {
        auto lnk = symbol_linkage(sym);
        if (lnk == bmi::Linkage::Internal || lnk == bmi::Linkage::Module)
        {
            return bmi::Visibility::Hidden;
        }
        return bmi::Visibility::Default;
    }

    bmi::BmiModule Session::export_bmi(FileId file) const
    {
        auto fit = files_.find(file);
        if (fit == files_.end())
        {
            fail(Error::Missing, "unknown file in export_bmi");
        }
        auto& fs = fit->second;
        if (!fs.module.is_named_module())
        {
            fail(Error::Type, "export_bmi requires a named module unit");
        }
        bmi::BmiModule out{};
        out.name                = fs.module.name;
        out.partition           = fs.module.partition;
        out.interface_unit      = fs.module.interface_unit;
        out.header.abi_hash     = bmi::target_abi_hash(types_.target());
        out.header.profile_hash = profile_key(graph_->profile());
        auto stxt               = graph_->source(file);
        auto src                = stxt.copy({0, stxt.size()});
        out.header.source_hash  = bmi::fnv1a_64_str(src);
        for (auto dep_file : fs.module.imports)
        {
            auto& dep = files_.at(dep_file);
            out.dependencies.push_back(
                {dep.module.name,
                 dep.module.partition,
                 0,
                 fs.module.reexports.contains(dep_file)}
            );
        }
        // Serialize reachable types into BMI type table.
        std::map<TypeId, std::uint32_t> type_map;
        auto intern_type = [&](auto&& self, TypeId tid) -> std::uint32_t
        {
            if (auto it = type_map.find(tid); it != type_map.end())
            {
                return it->second;
            }
            auto&         t   = types_.get(tid);
            std::uint32_t idx = std::uint32_t(out.types.size());
            out.types.emplace_back();
            type_map.emplace(tid, idx);
            bmi::BmiType bt{};
            bt.cv = t.cv;
            switch (t.kind)
            {
                case TypeKind::Builtin:
                    bt.kind    = bmi::BmiTypeKind::Builtin;
                    bt.builtin = t.builtin;
                    break;
                case TypeKind::MetaInfo:
                    bt.kind = bmi::BmiTypeKind::MetaInfo;
                    break;
                case TypeKind::Pointer:
                    bt.kind    = bmi::BmiTypeKind::Pointer;
                    bt.element = self(self, t.element);
                    break;
                case TypeKind::LReference:
                    bt.kind    = bmi::BmiTypeKind::LRef;
                    bt.element = self(self, t.element);
                    break;
                case TypeKind::RReference:
                    bt.kind    = bmi::BmiTypeKind::RRef;
                    bt.element = self(self, t.element);
                    break;
                case TypeKind::Array:
                    bt.kind    = bmi::BmiTypeKind::Array;
                    bt.element = self(self, t.element);
                    bt.extent  = t.extent;
                    break;
                case TypeKind::Function:
                {
                    bt.kind    = bmi::BmiTypeKind::Function;
                    bt.element = self(self, t.element);
                    for (auto p : t.parameters)
                    {
                        bt.params.push_back(self(self, p));
                    }
                    break;
                }
                case TypeKind::Record:
                {
                    bt.kind = bmi::BmiTypeKind::Record;
                    bt.name = reflection_identifier({ReflectKind::Type, tid});
                    if (auto* rec = types_.record(tid))
                    {
                        bt.is_union = rec->is_union;
                        for (auto& fld : rec->members)
                        {
                            bt.fields.push_back(
                                {fld.name,
                                 self(self, fld.type),
                                 fld.access,
                                 fld.offset}
                            );
                        }
                    }
                    break;
                }
                case TypeKind::Enum:
                {
                    bt.kind = bmi::BmiTypeKind::Enum;
                    bt.name = reflection_identifier({ReflectKind::Type, tid});
                    bt.element     = self(self, t.element);
                    bt.scoped_enum = t.scoped_enum;
                    if (auto eit = reflected_enum_order_.find(t.entity);
                        eit != reflected_enum_order_.end())
                    {
                        for (auto esym : eit->second)
                        {
                            auto& ed = scopes_.get(esym);
                            bt.enumerators.push_back(
                                {ed.name, ed.constant ? ed.constant->bits : 0u}
                            );
                        }
                    }
                    break;
                }
                default:
                    bt.kind    = bmi::BmiTypeKind::Builtin;
                    bt.builtin = Builtin::Void;
                    break;
            }
            out.types[idx] = std::move(bt);
            return idx;
        };
        std::vector<vm::Function>              exported_vm_funcs;
        std::map<std::uint32_t, std::uint32_t> vm_fn_remap;
        for (auto sym : fs.module.exports)
        {
            auto&          d = scopes_.get(sym);
            bmi::BmiSymbol bs{};
            bs.name           = d.name;
            bs.qualified_name = canonical_symbol_key(sym);
            bs.linkage        = symbol_linkage(sym);
            bs.visibility     = symbol_visibility(sym);
            if (d.kind == NameKind::Function)
            {
                bs.kind = bmi::BmiSymbolKind::Function;
            }
            else if (d.kind == NameKind::Variable)
            {
                bs.kind = bmi::BmiSymbolKind::Variable;
            }
            else if (d.kind == NameKind::Namespace)
            {
                bs.kind = bmi::BmiSymbolKind::Namespace;
            }
            else if (d.kind == NameKind::Type)
            {
                bs.kind = type_alias_symbols_.contains(sym)
                              ? bmi::BmiSymbolKind::TypeAlias
                              : bmi::BmiSymbolKind::Type;
            }
            if (d.type)
            {
                bs.type_index = intern_type(intern_type, d.type);
            }
            if (d.constant)
            {
                bs.has_constant   = true;
                bs.constant_value = *d.constant;
            }
            if (d.kind == NameKind::Function)
            {
                if (auto fid = function_ids_.find(sym);
                    fid != function_ids_.end()
                    && defined_functions_.contains(sym))
                {
                    auto [it, ins] = vm_fn_remap.emplace(
                        fid->second,
                        std::uint32_t(exported_vm_funcs.size())
                    );
                    if (ins)
                    {
                        exported_vm_funcs.push_back(functions_.at(fid->second));
                    }
                    bs.vm_function_index = it->second;
                }
            }
            auto sig_key =
                bs.qualified_name + "#" + std::to_string(unsigned(bs.kind));
            if (d.type)
            {
                sig_key += "#" + canonical_type_key(d.type);
            }
            if (bs.has_constant)
            {
                sig_key += "=" + std::to_string(bs.constant_value.bits);
            }
            bs.odr_hash     = bmi::fnv1a_64_str(sig_key);
            Reflection refl = d.kind == NameKind::Type
                                  ? Reflection{ReflectKind::Type, d.type, sym}
                                  : Reflection{ReflectKind::Entity, {}, sym};
            bs.stable_meta_hash = compute_stable_identity(refl).hash;
            out.symbols.push_back(std::move(bs));
        }
        if (!exported_vm_funcs.empty())
        {
            out.vm_bitcode = compute::encode(
                vm::Program(std::move(exported_vm_funcs), opt_.vm)
            );
        }
        out.header.interface_hash = bmi::compute_interface_hash(out);
        return out;
    }

    void Session::restore_alias_interface(FileId file, bmi::BmiModule const& mod)
    {
        auto& state = files_.at(file);
        if (!state.module.implicit || state.module.name != mod.name || state.closed
            || !state.root || state.next || !state.module.exports.empty()
            || !mod.vm_bitcode.empty() || !mod.dependencies.empty())
            fail(Error::InvalidBytecode, "unexpected alias interface context");
        for (auto const& symbol : mod.symbols)
            if (symbol.kind != bmi::BmiSymbolKind::TypeAlias
                || symbol.linkage != bmi::Linkage::External || symbol.has_constant)
                fail(Error::InvalidBytecode, "expected a public alias");
        import_bmi(file, mod);
        for (auto id : scopes_.declarations(state.file_scope))
            if (type_alias_symbols_.contains(id)) state.module.exports.insert(id);
    }

    void Session::import_bmi(
        FileId file, bmi::BmiModule const& mod,
        std::optional<std::span<std::string_view const>> names)
    {
        if (sealed_)
        {
            fail(Error::Conflict, "cannot import BMI into sealed session");
        }
        auto fit = files_.find(file);
        if (fit == files_.end())
        {
            fail(Error::Missing, "unknown target file in import_bmi");
        }
        std::set<std::string_view> requested;
        if (names)
        {
            requested.insert(names->begin(), names->end());
            auto missing = requested;
            for (auto const& symbol : mod.symbols)
                if (symbol.linkage == bmi::Linkage::External) missing.erase(symbol.name);
            if (!missing.empty()) fail(Error::Missing, "missing BMI export");
            if (requested.empty()) return;
        }
        auto scope  = fit->second.scope;
        auto origin = native_meta_node(fit->second.root);
        // Start at visible declarations. A sparse memo keeps the cost of a
        // projection proportional to its type closure, even for large BMIs.
        std::unordered_map<std::uint32_t, TypeId> local_types;
        unsigned depth = 0;
        auto materialize = [&](auto&& self, std::uint32_t idx) -> TypeId
        {
            if (idx >= mod.types.size())
                fail(Error::InvalidBytecode, "BMI type index out of bounds");
            if (auto hit = local_types.find(idx); hit != local_types.end())
                return hit->second;
            // Record shells are memoized before following their fields.
            // Malformed non-nominal cycles must not exhaust the native stack.
            if (++depth > std::min<std::size_t>(opt_.depth, 256))
                fail(Error::InvalidBytecode, "cyclic or excessively deep BMI type");
            auto&  bt = mod.types[idx];
            if (bt.kind > bmi::BmiTypeKind::MetaInfo || bt.cv > CV::ConstVolatile
                || (bt.kind == bmi::BmiTypeKind::Builtin && bt.builtin >= Builtin::Count))
                fail(Error::InvalidBytecode, "invalid BMI type descriptor");
            TypeId res{};
            switch (bt.kind)
            {
                case bmi::BmiTypeKind::Builtin:
                    res = types_.builtin(bt.builtin);
                    break;
                case bmi::BmiTypeKind::MetaInfo:
                    res = types_.meta_info();
                    break;
                case bmi::BmiTypeKind::Pointer:
                    res = types_.pointer(self(self, bt.element));
                    break;
                case bmi::BmiTypeKind::LRef:
                    res = types_.ref(self(self, bt.element), true);
                    break;
                case bmi::BmiTypeKind::RRef:
                    res = types_.ref(self(self, bt.element), false);
                    break;
                case bmi::BmiTypeKind::Array:
                    res = types_.array(self(self, bt.element), bt.extent);
                    break;
                case bmi::BmiTypeKind::Function:
                {
                    std::vector<TypeId> ps;
                    for (auto p : bt.params)
                    {
                        ps.push_back(self(self, p));
                    }
                    res =
                        types_.function(self(self, bt.element), std::move(ps));
                    break;
                }
                case bmi::BmiTypeKind::Record:
                {
                    auto ent         = native_meta_node(origin);
                    res              = types_.nominal(TypeKind::Record, ent);
                    local_types[idx] = res;
                    std::vector<RecordMember> fields;
                    auto mscope = scopes_.create(file, scope, true);
                    for (auto& f : bt.fields)
                    {
                        auto ft   = self(self, f.type_index);
                        auto fn   = native_meta_node(ent);
                        auto fsym = scopes_.declare(
                            mscope,
                            {f.name, NameKind::Variable, ft, fn, file, 0}
                        );
                        data_members_.insert(fsym);
                        reflected_fields_.emplace(
                            fsym,
                            ReflectedField{res, f.access, false}
                        );
                        reflected_record_order_[ent].push_back(fsym);
                        fields.push_back({f.name, ft, fn, f.access, f.offset});
                    }
                    (void)types_
                        .define_record(res, bt.is_union, std::move(fields));
                    reflected_record_order_.try_emplace(ent);
                    nominal_scopes_.emplace(ent, mscope);
                    reflected_class_scopes_.emplace(mscope, res);
                    scopes_.complete_class(mscope);
                    scopes_.close(mscope);
                    break;
                }
                case bmi::BmiTypeKind::Enum:
                {
                    auto ent   = native_meta_node(origin);
                    auto under = self(self, bt.element);
                    res        = types_.nominal(
                        TypeKind::Enum,
                        ent,
                        under,
                        bt.scoped_enum
                    );
                    enum_definitions_.insert(ent);
                    auto mscope = scopes_.create(file, scope);
                    auto repr = types_.integral(under);
                    if (!repr) fail(Error::InvalidBytecode, "invalid BMI enum base");
                    auto fmt = repr->format;
                    for (auto& e : bt.enumerators)
                    {
                        auto en   = native_meta_node(ent);
                        auto esym = scopes_.declare(
                            mscope,
                            {e.name,
                             NameKind::Enumerator,
                             res,
                             en,
                             file,
                             0,
                             {},
                             false,
                             Integer::make(fmt, e.value)}
                        );
                        reflected_enum_order_[ent].push_back(esym);
                    }
                    nominal_scopes_.emplace(ent, mscope);
                    scopes_.close(mscope);
                    break;
                }
            }
            if (bt.cv != CV::None)
            {
                res = types_.qualify(res, bt.cv);
            }
            local_types[idx] = res;
            --depth;
            return res;
        };
        std::optional<vm::Program> decoded_vm;
        for (auto const& s : mod.symbols)
        {
            if (s.linkage != bmi::Linkage::External
                || (names && !requested.contains(s.name))) continue;
            if (s.kind > bmi::BmiSymbolKind::TypeAlias)
                fail(Error::InvalidBytecode, "invalid BMI symbol kind");
            if (s.kind == bmi::BmiSymbolKind::Function && s.vm_function_index != vm::invalid)
            {
                if (!decoded_vm) decoded_vm.emplace(compute::decode(mod.vm_bitcode));
                if (s.vm_function_index >= decoded_vm->size())
                    fail(Error::InvalidBytecode, "invalid BMI function index");
                // The original semantic codec has no relocation table for
                // VM call targets. A projection must not rebind an old slot
                // to a different function in the destination session.
                if (names)
                    for (auto const& op : decoded_vm->function(s.vm_function_index).code)
                        if (op.op == vm::Op::Call || op.op == vm::Op::FuncAddr
                            || op.op == vm::Op::ArmCleanup)
                            fail(Error::Unsupported, "projected BMI requires VM relocations");
            }
            auto syn = native_meta_node(origin);
            auto ty = s.kind == bmi::BmiSymbolKind::Namespace
                ? TypeId{} : materialize(materialize, s.type_index);
            NameKind nk =
                s.kind == bmi::BmiSymbolKind::Function    ? NameKind::Function
                : s.kind == bmi::BmiSymbolKind::Variable  ? NameKind::Variable
                : s.kind == bmi::BmiSymbolKind::Namespace ? NameKind::Namespace
                                                          : NameKind::Type;
            ScopeId mscope{};
            if (nk == NameKind::Type && ty
                && (types_.get(ty).kind == TypeKind::Record
                    || types_.get(ty).kind == TypeKind::Enum))
            {
                if (auto nit = nominal_scopes_.find(types_.get(ty).entity);
                    nit != nominal_scopes_.end())
                {
                    mscope = nit->second;
                }
            }
            Declaration decl{s.name, nk, ty, syn, file, 0, mscope, true};
            if (s.has_constant)
            {
                decl.constant = s.constant_value;
            }
            auto sym = scopes_.declare(scope, std::move(decl));
            if (s.kind == bmi::BmiSymbolKind::TypeAlias)
            {
                type_alias_symbols_.insert(sym);
            }
            if (ty)
            {
                publish_type(syn, ty);
            }
            if (nk == NameKind::Function && decoded_vm
                && s.vm_function_index < decoded_vm->size())
            {
                auto id        = function_slot(sym, true);
                functions_[id] = decoded_vm->function(s.vm_function_index);
                defined_functions_.insert(sym);
                ++stats_.functions;
            }
        }
    }

    void Session::register_deduction_guide(Tree& tree, NodeId n, ScopeId scope)
    {
        if (annotation_ || tree.direct(n, "explicit-specifier")
            || tree.direct(n, "requires-clause"))
        {
            fail(Error::Unsupported, "explicit or constrained deduction guide");
        }
        auto name   = tree.direct(n, "simple-template-name"),
             result = tree.direct(n, "simple-template-id"),
             params = tree.direct(n, "parameter-declaration-clause");
        if (!name || !result)
        {
            fail(Error::Conflict, "deduction guide shape");
        }
        auto sym = single_name(tree, tree.simple_identifier(name), scope);
        bool same_scope =
            scopes_.get(sym).declaring_scope == scope
            || (namespace_scopes_.contains(scope)
                && namespace_scopes_.contains(scopes_.get(sym).declaring_scope)
                && std::ranges::any_of(
                    scopes_.existing(scope, scopes_.get(sym).name),
                    [&](SymbolId x)
                    {
                        return x == sym;
                    }
                ));
        if (!record_templates_.contains(sym) || !same_scope
            || type_template_symbol(tree, result, scope) != sym)
        {
            fail(
                Error::Type,
                "guide must name its class template in the same scope"
            );
        }
        if (!record_families_.at(sym).type_arity
            || record_templates_.at(sym).is_union)
        {
            fail(
                Error::Unsupported,
                "guide requires fixed type parameter aggregate"
            );
        }
        Guide guide{n};
        if (params)
        {
            for (auto t : tree.tokens(params, opt_.max_region_nodes))
            {
                if (tree.get(t).token == Token::Ellipsis)
                {
                    fail(Error::Unsupported, "variadic deduction guide");
                }
            }
            for (auto p : tree.collect(
                     params,
                     "parameter-declaration",
                     opt_.max_region_nodes
                 ))
            {
                auto sp   = tree.direct(p, "decl-specifier-seq");
                auto spec = specifiers(tree, sp, scope);
                if (spec.automatic || spec.constant || spec.immediate
                    || spec.constinit_ || spec.external || spec.static_
                    || spec.typedef_ || tree.direct(p, "initializer-clause")
                    || tree.direct(p, "attribute-specifier-seq"))
                {
                    fail(
                        Error::Unsupported,
                        "guide parameter specifier or default"
                    );
                }
                auto d = tree.direct(p, "declarator");
                if (!d)
                {
                    d = tree.direct(p, "abstract-declarator");
                }
                auto param = declarator(tree, d, spec.type, scope);
                if (!types_.arithmetic(param.type))
                {
                    fail(
                        Error::Unsupported,
                        "only by-value arithmetic guide parameters"
                    );
                }
                guide.parameters.push_back(types_.unqualify(param.type));
                publish_type(p, param.type);
            }
        }
        guide.result = templates_.normalize_arguments(
            template_ids_.at(sym),
            1,
            explicit_template_arguments(tree, result, scope)
        );
        if (guide.result.size() != record_families_.at(sym).type_arity
            || std::ranges::any_of(
                guide.result,
                [&](auto a)
                {
                    return a.kind != templates::ArgKind::Type
                           || !types_.arithmetic(a.type);
                }
            ))
        {
            fail(Error::Unsupported, "nonconcrete deduction guide result");
        }
        auto& guides = deduction_guides_[sym];
        if (guides.size() >= opt_.max_functions)
        {
            fail(Error::Budget, "deduction guide budget");
        }
        if (std::ranges::any_of(
                guides,
                [&](auto& old)
                {
                    return old.parameters == guide.parameters;
                }
            ))
        {
            fail(Error::Type, "duplicate deduction guide signature");
        }
        guides.push_back(std::move(guide));
        publish(
            name,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(sym).syntax)
        );
        publish(
            result,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(sym).syntax)
        );
    }

    std::optional<Session::Spec> Session::deduced_class_spec(
        Tree&    tree,
        NodeId   sp,
        NodeId   list,
        ScopeId  scope,
        Builder* body
    )
    {
        (void)body;
        auto toks     = tree.tokens(sp, opt_.max_region_nodes);
        bool has_qual = std::ranges::any_of(
            toks,
            [&](NodeId t)
            {
                return tree.get(t).token == Token::ScopeResolution;
            }
        );
        auto cores = tree.collect(sp, "named-type-core", 4);
        if (cores.empty())
        {
            return {};
        }
        NodeId core = cores.back();
        auto   name = tree.direct(core, "simple-template-name");
        if (!name)
        {
            return {};
        }
        SymbolId sym{};
        try
        {
            sym = has_qual ? unique_syntax(tree, core, scope)
                           : unique_syntax(tree, core, scope);
        }
        catch (...)
        {
            return {};
        }
        auto cid = canonical_type_template(sym);
        if (!record_templates_.contains(cid)
            && !ast_class_templates_.contains(cid))
        {
            return {};
        }
        if (annotation_)
        {
            fail(Error::Unsupported, "CTAD during template instantiation");
        }
        auto items = tree.collect(list, "init-declarator", 2);
        if (items.size() != 1)
        {
            fail(Error::Unsupported, "multiple deduced class declarators");
        }
        auto dn   = tree.direct(items[0], "declarator"),
             init = tree.direct(items[0], "initializer");
        if (!dn || !init || tree.tokens(dn, 2).size() != 1)
        {
            fail(Error::Unsupported, "CTAD requires plain variable declarator");
        }
        auto init_val = initializer_expression(tree, init, true);
        auto deduced  = deduce_class_template_type(tree, cid, scope, init_val);
        if (!deduced)
        {
            fail(
                Error::Unsupported,
                "class template argument deduction failed"
            );
        }
        Spec out_spec{};
        out_spec.type   = *deduced;
        auto core_range = tree.get(core).span.range;
        for (auto tok : toks)
        {
            auto r = tree.get(tok).span.range;
            if (r.begin >= core_range.begin && r.end() <= core_range.end())
            {
                continue;
            }
            auto k = tree.get(tok).token;
            if (k == Token::KwConst)
            {
                out_spec.cv = merge(out_spec.cv, CV::Const);
            }
            else if (k == Token::KwVolatile)
            {
                out_spec.cv = merge(out_spec.cv, CV::Volatile);
            }
            else if (k == Token::KwConstexpr)
            {
                out_spec.constant = true;
            }
            else if (k == Token::KwConstinit)
            {
                out_spec.constinit_ = true;
            }
            else if (k == Token::KwStatic)
            {
                out_spec.static_ = true;
            }
            else if (k == Token::KwInline)
            {
                out_spec.inline_ = true;
            }
        }
        if (out_spec.constant)
        {
            out_spec.cv = merge(out_spec.cv, CV::Const);
        }
        out_spec.type = types_.qualify(*deduced, out_spec.cv);
        if (auto git = deduction_guides_.find(cid);
            git != deduction_guides_.end() && !git->second.empty())
        {
            publish(
                core,
                DeductionGuideTarget,
                st::Value::node(git->second.front().syntax)
            );
        }
        publish(
            core,
            st::Field(st::Facet::Binding),
            st::Value::node(scopes_.get(cid).syntax)
        );
        publish_type(sp, out_spec.type);
        return out_spec;
    }

    void Session::analyze_declaration(
        Tree&       tree,
        NodeId      n,
        ScopeId     scope,
        Builder*    body,
        LinkageSpec linkage
    )
    {
        Depth d(*this);
        bool  cpp_linkage = linkage == LinkageSpec::Cpp;
        bool  c_linkage   = linkage == LinkageSpec::C;
        if (tree.get(n).symbol == "unit-item" && tree.kids(n).size() > 1)
        {
            auto ts = tree.tokens(n, 8);
            if (!ts.empty() && tree.spelling(ts.front()) == "module")
            {
                if (ts.size() == 2
                    && tree.get(ts.back()).token == Token::Semicolon)
                {
                    module_fragment(tree, n, scope, false);
                    return;
                }
                if (ts.size() == 4 && tree.get(ts[1]).token == Token::Colon
                    && tree.get(ts[2]).token == Token::KwPrivate
                    && tree.get(ts[3]).token == Token::Semicolon)
                {
                    module_fragment(tree, n, scope, true);
                    return;
                }
            }
        }
        n      = unwrap_decl(tree, n);
        auto s = tree.get(n).symbol;
        if (s == "module-declaration")
        {
            if (body || linkage != LinkageSpec::None)
            {
                fail(Error::Type, "module declaration in nested context");
            }
            module_header(tree, n, scope);
            return;
        }
        if (s == "global-module-fragment" || s == "private-module-fragment")
        {
            if (body || linkage != LinkageSpec::None)
            {
                fail(Error::Type, "module fragment in nested context");
            }
            module_fragment(tree, n, scope, s == "private-module-fragment");
            if (auto seq = tree.direct(n, "declaration-seq"))
            {
                analyze_declaration(tree, seq, scope);
            }
            return;
        }
        if (s == "module-import-declaration")
        {
            if (body || linkage != LinkageSpec::None)
            {
                fail(Error::Type, "module import in nested context");
            }
            module_import(tree, n, scope);
            return;
        }
        if (s == "export-declaration")
        {
            auto& f = files_.at(tree.get(n).span.file);
            if (body || linkage != LinkageSpec::None || scope != f.scope
                || !f.module.interface_unit || f.module.private_fragment)
            {
                fail(Error::Type, "export requires module interface purview");
            }
            if (auto decl = tree.direct(n, "name-declaration"))
            {
                auto inner = unwrap_decl(tree, decl);
                if (tree.get(inner).symbol == "module-import-declaration")
                {
                    module_import(tree, inner, scope, true);
                    return;
                }
            }
            f.module.imports_closed = true;
            if (auto decl = tree.direct(n, "name-declaration"))
            {
                export_functions(tree, decl, scope);
            }
            else if (auto seq = tree.direct(n, "declaration-seq"))
            {
                export_functions(tree, seq, scope);
            }
            return;
        }
        if (s != "translation-unit" && s != "declaration-seq"
            && s != "unit-sequence")
        {
            auto& unit = files_.at(tree.get(n).span.file);
            if (scope == unit.scope && unit.module.is_named_module())
            {
                unit.module.imports_closed = true;
            }
        }
        if (s == "linkage-specification")
        {
            if (body
                || (scopes_.parent(scope)
                    && !namespace_scopes_.contains(scope)))
            {
                fail(Error::Type, "language linkage requires namespace scope");
            }
            auto lang = tree.direct(n, "unevaluated-string");
            if (!lang)
            {
                fail(Error::Conflict, "language linkage string missing");
            }
            auto spelling = string_data(tree, lang, true).bytes;
            if (spelling != "C++" && spelling != "C")
            {
                fail(
                    Error::Unsupported,
                    "non-C++ language linkage needs target ABI and cross-scope "
                    "linkage identity"
                );
            }
            auto child_linkage =
                spelling == "C" ? LinkageSpec::C : LinkageSpec::Cpp;
            if (auto seq = tree.direct(n, "declaration-seq"))
            {
                analyze_declaration(tree, seq, scope, nullptr, child_linkage);
            }
            else if (auto decl = tree.direct(n, "name-declaration"))
            {
                analyze_declaration(tree, decl, scope, nullptr, child_linkage);
            }
            return;
        }
        if (cpp_linkage && s != "declaration-seq" && s != "function-definition"
            && s != "simple-declaration" && s != "empty-declaration"
            && s != "template-declaration")
        {
            fail(
                Error::Unsupported,
                "explicit C++ linkage currently supports ordinary functions "
                "only"
            );
        }
        if (s == "asm-declaration")
        {
            auto tokens_node = tree.direct(n, "balanced-token-seq");
            if (body)
            {
                if (tokens_node && !tree.direct(n, "attribute-specifier-seq"))
                {
                    auto ts = tree.tokens(tokens_node, opt_.max_region_nodes);
                    if (!ts.empty())
                    {
                        using namespace lexer::rules_detail;
                        auto profile =
                            pg::SyntaxLexerProfile(graph_->profile());
                        auto txt  = tree.text(ts[0]);
                        auto scan = scan_literal(txt, profile, true);
                        if (auto* str = std::get_if<std::string>(&scan.value);
                            str && !scan.bad())
                        {
                            std::string_view asm_tpl = *str;
                            auto             file    = tree.get(n).span.file;
                            if (asm_tpl == "syscall")
                            {
                                // Recognize only the four-register NextOS SDK
                                // gate. Never silently reduce it to a fence.
                                constexpr std::string_view Shape[] = {
                                    "", ":", "\"=a\"", "(", "", ")", ":",
                                    "\"a\"", "(", "", ")", ",",
                                    "\"D\"", "(", "", ")", ",",
                                    "\"S\"", "(", "", ")", ",",
                                    "\"d\"", "(", "", ")", ":",
                                    "\"rcx\"", ",", "\"r11\"", ",", "\"memory\""
                                };
                                if (ts.size() != std::size(Shape))
                                    fail(Error::Unsupported, "unsupported syscall operands");
                                for (std::size_t I = 1; I < ts.size(); ++I)
                                {
                                    if (Shape[I].empty()
                                            ? tree.get(ts[I]).token != Token::Identifier
                                            : tree.text(ts[I]) != Shape[I])
                                        fail(Error::Unsupported, "unsupported syscall constraints");
                                }
                                auto Word = types_.builtin(Builtin::ULongLong);
                                auto Operand = [&](std::size_t Index)
                                {
                                    auto Id = single_name(tree, ts[Index], scope);
                                    return symbol_expression(Id, *body);
                                };
                                std::array<TypeId, 4> Types{Word, Word, Word, Word};
                                std::array<std::uint32_t, 4> Args{};
                                for (std::size_t I = 0; I < Args.size(); ++I)
                                    Args[I] = converted(*body, Operand(9 + 5 * I), Word);
                                auto Result = emit_backend_intrinsic_call(
                                    *body, "__luna_nextos_syscall", Word,
                                    Types, Args, file, n
                                );
                                auto Output = Operand(4);
                                if (Output.expr.type != Word)
                                    fail(Error::Type, "syscall requires a u64 result");
                                store_lvalue(*body, Output, Result);
                                return;
                            }
                            if (asm_tpl == "pause")
                            {
                                (void)emit_backend_intrinsic_call(
                                    *body,
                                    "__builtin_ia32_pause",
                                    types_.builtin(Builtin::Void),
                                    {},
                                    {},
                                    file,
                                    n
                                );
                                return;
                            }
                            if (asm_tpl == "ud2")
                            {
                                (void)emit_backend_intrinsic_call(
                                    *body,
                                    "__builtin_trap",
                                    types_.builtin(Builtin::Void),
                                    {},
                                    {},
                                    file,
                                    n
                                );
                                return;
                            }
                            if (asm_tpl.starts_with("movq %%gs:0x"))
                            {
                                auto rest = asm_tpl.substr(
                                    std::string_view("movq %%gs:0x").size()
                                );
                                auto comma = rest.find(',');
                                if (comma != std::string_view::npos
                                    && rest.substr(comma).find("%0")
                                           != std::string_view::npos)
                                {
                                    std::uint64_t gs_off = 0;
                                    bool          hex_ok = comma > 0;
                                    for (char ch : rest.substr(0, comma))
                                    {
                                        gs_off <<= 4;
                                        if (ch >= '0' && ch <= '9')
                                        {
                                            gs_off |= std::uint64_t(ch - '0');
                                        }
                                        else if (ch >= 'a' && ch <= 'f')
                                        {
                                            gs_off |=
                                                std::uint64_t(ch - 'a' + 10);
                                        }
                                        else if (ch >= 'A' && ch <= 'F')
                                        {
                                            gs_off |=
                                                std::uint64_t(ch - 'A' + 10);
                                        }
                                        else
                                        {
                                            hex_ok = false;
                                            break;
                                        }
                                    }
                                    // Expect: `:<cstr>(<ident>)` after ts[0]
                                    if (hex_ok && ts.size() >= 6
                                        && tree.get(ts[1]).token == Token::Colon
                                        && tree.get(ts[3]).token
                                               == Token::LeftParen
                                        && tree.get(ts[4]).token
                                               == Token::Identifier
                                        && tree.get(ts[5]).token
                                               == Token::RightParen)
                                    {
                                        auto sym =
                                            single_name(tree, ts[4], scope);
                                        auto x = symbol_expression(sym, *body);
                                        auto u64_t =
                                            types_.builtin(Builtin::ULongLong);
                                        auto off_reg = body->integer(
                                            Integer::make(
                                                types_.integral(u64_t)->format,
                                                gs_off
                                            )
                                        );
                                        std::array<TypeId, 1> ptypes{u64_t};
                                        std::array<std::uint32_t, 1> pargs{
                                            off_reg
                                        };
                                        auto val_reg =
                                            emit_backend_intrinsic_call(
                                                *body,
                                                "__builtin_readgsqword",
                                                u64_t,
                                                ptypes,
                                                pargs,
                                                file,
                                                n
                                            );
                                        std::uint32_t out_reg = val_reg;
                                        if (types_.get(x.expr.type).kind
                                            == TypeKind::Pointer)
                                        {
                                            out_reg = body->ptr_cast(
                                                val_reg,
                                                types_.unqualify(x.expr.type),
                                                2
                                            );
                                        }
                                        else if (
                                            auto fmt =
                                                types_.integral(x.expr.type)
                                        )
                                        {
                                            out_reg = body->cast(
                                                val_reg,
                                                fmt->format
                                            );
                                        }
                                        store_lvalue(*body, x, out_reg);
                                        return;
                                    }
                                }
                            }
                        }
                    }
                }
                body->emit({.op = vm::Op::NonConstant});
                return;
            }
            if (tree.direct(n, "attribute-specifier-seq"))
            {
                fail(Error::Unsupported, "attributed assembly declaration");
            }
            auto tokens = tokens_node;
            if (!tokens)
            {
                fail(Error::Conflict, "asm declaration missing operand");
            }
            auto text = string_data(tree, tokens, true);
            if (!text.bytes.empty())
            {
                fail(
                    Error::Unsupported,
                    "nonempty assembly requires target backend and effect "
                    "analysis"
                );
            }
            return;
        }
        if (s == "deduction-guide")
        {
            if (body || cpp_linkage)
            {
                fail(Error::Type, "deduction guide requires namespace scope");
            }
            register_deduction_guide(tree, n, scope);
            return;
        }
        if (s == "empty-declaration")
        {
            return;
        }
        if (s == "attribute-declaration")
        {
            attributes(
                tree,
                tree.direct(n, "attribute-specifier-seq"),
                AttrPosition::Standalone,
                scope
            );
            return;
        }
        if (s == "namespace-definition")
        {
            if (body)
            {
                fail(Error::Type, "namespace in block scope");
            }
            namespace_definition(tree, n, scope);
            return;
        }
        if (s == "namespace-alias-definition")
        {
            if (body)
            {
                fail(Error::Unsupported, "block namespace alias");
            }
            namespace_alias(tree, n, scope);
            return;
        }
        if (s == "using-directive")
        {
            auto target = tree.direct(n, "qualified-namespace-specifier"),
                 part   = tree.direct(n, "splice-specifier");
            if ((!target && !part) || tree.direct(n, "attribute-specifier-seq"))
            {
                fail(Error::Unsupported, "attributed using directive");
            }
            SymbolId sym{};
            if (part)
            {
                auto r = splice(tree, part, scope);
                if (r.kind != ReflectKind::Entity || !r.symbol)
                {
                    fail(
                        Error::Type,
                        "using directive splice must name a namespace"
                    );
                }
                sym    = r.symbol;
                target = part;
            }
            else
            {
                sym = unique_syntax(tree, target, scope);
            }
            auto& d = scopes_.get(sym);
            if (d.kind != NameKind::Namespace || !d.member_scope)
            {
                fail(Error::Type, "using directive requires a namespace");
            }
            scopes_.using_namespace(
                scope,
                d.member_scope,
                tree.get(n).span.range.end()
            );
            publish(
                target,
                st::Field(st::Facet::Binding),
                st::Value::node(d.syntax)
            );
            return;
        }
        if (s == "using-declaration")
        {
            auto list = tree.direct(n, "using-declarator-list");
            if (!list)
            {
                fail(Error::Conflict, "missing using-declarator-list");
            }
            for (auto tok : tree.tokens(list, 4096))
            {
                if (tree.get(tok).token == Token::Ellipsis)
                {
                    fail(Error::Unsupported, "using pack expansion");
                }
            }
            for (auto item :
                 tree.collect(list, "using-declarator", opt_.max_region_nodes))
            {
                auto found = lookup_syntax(tree, item, scope);
                require(found.status);
                for (auto sym : found.symbols)
                {
                    auto& decl = scopes_.get(sym);
                    if (data_members_.contains(sym)
                        || decl.kind == NameKind::Namespace)
                    {
                        fail(
                            Error::Unsupported,
                            "class member or namespace using-declaration"
                        );
                    }
                    scopes_
                        .introduce(scope, sym, tree.get(item).span.range.end());
                }
                if (found.symbols.size() == 1)
                {
                    publish(
                        item,
                        st::Field(st::Facet::Binding),
                        st::Value::node(
                            scopes_.get(found.symbols.front()).syntax
                        )
                    );
                }
            }
            return;
        }
        if (s == "using-enum-declaration")
        {
            auto target = tree.direct(n, "using-enum-declarator");
            if (!target)
            {
                fail(Error::Conflict, "missing using-enum target");
            }
            auto  id   = unique_syntax(tree, target, scope);
            auto& decl = scopes_.get(id);
            if (decl.kind != NameKind::Type
                || types_.get(decl.type).kind != TypeKind::Enum
                || !decl.member_scope)
            {
                fail(Error::Type, "using enum requires enumeration");
            }
            if (!enum_definitions_.contains(types_.get(decl.type).entity))
            {
                fail(Error::Unsupported, "using enum before definition");
            }
            for (auto sym : scopes_.members(decl.member_scope))
            {
                scopes_.introduce(scope, sym, tree.get(n).span.range.end());
            }
            publish(
                target,
                st::Field(st::Facet::Binding),
                st::Value::node(decl.syntax)
            );
            return;
        }
        if (s == "opaque-enum-declaration")
        {
            (void)enum_declaration(tree, n, scope, true);
            return;
        }
        if (s == "translation-unit" || s == "declaration-seq"
            || s == "unit-sequence")
        {
            for (auto item : tree.kids(n))
            {
                auto sym = tree.get(item).symbol;
                if (sym.starts_with("$?"))
                {
                    item = tree.unwrap_optional(item);
                    if (!item)
                    {
                        continue;
                    }
                }
                if (!body)
                {
                    auto inner = unwrap_decl(tree, item);
                    auto isym  = tree.get(inner).symbol;
                    if (isym != "namespace-definition"
                        && isym != "export-declaration")
                    {
                        auto file     = tree.get(item).span.file;
                        auto item_end = tree.get(item).span.range.end();
                        for (auto ns : namespace_scopes_)
                        {
                            if (scopes_.file_of(ns) != file || ns == scope)
                            {
                                continue;
                            }
                            bool is_anc = false;
                            for (auto p = scope; p; p = scopes_.parent(p))
                            {
                                if (p == ns)
                                {
                                    is_anc = true;
                                    break;
                                }
                            }
                            if (!is_anc)
                            {
                                scopes_.advance_if_open(ns, item_end);
                            }
                        }
                    }
                }
                analyze_declaration(tree, item, scope, body, linkage);
                if (!body)
                {
                    scopes_.advance_chain(
                        scope,
                        tree.get(item).span.range.end()
                    );
                }
            }
            return;
        }
        if (s == "consteval-block-declaration")
        {
            if (linkage != LinkageSpec::None || annotation_)
            {
                fail(
                    Error::Unsupported,
                    "consteval block in linkage or template instantiation"
                );
            }
            auto compound = tree.direct(n, "compound-statement");
            if (!compound)
            {
                fail(Error::Conflict, "consteval block body missing");
            }
            // A consteval block is an immediately invoked static consteval
            // void function, not an inline fragment of its enclosing VM.
            Builder frame(opt_.lowering);
            frame.immediate_context = true;
            frame.object_scopes.emplace_back();
            FunctionContext context{
                types_.builtin(Builtin::Void),
                frame,
                {},
                true
            };
            statement(tree, compound, scope, context);
            cleanup(frame, 0);
            frame.object_scopes.pop_back();
            frame.emit({.op = vm::Op::ReturnVoid});
            auto result = evaluate_program(std::move(frame));
            if (result.status != Status::Valid)
            {
                fail(result.error, result.message.c_str());
            }
            publish(
                n,
                st::Field(st::Facet::Constraints),
                st::Value::boolean(true)
            );
            return;
        }
        if (s == "static_assert-declaration")
        {
            static_assertion(tree, n, scope);
            return;
        }
        if (s == "alias-declaration")
        {
            auto rhs = tree.direct(n, "defining-type-id");
            auto k   = tree.kids(n);
            if (!rhs || k.size() != 5
                || tree.get(k[1]).token != Token::Identifier)
            {
                fail(Error::Unsupported, "alias attributes/shape");
            }
            auto type  = type_id(tree, rhs, scope);
            auto token = k[1];
            auto alias = scopes_.declare(
                scope,
                {tree.identifier(token),
                 NameKind::Type,
                 type,
                 annotation_node(n),
                 tree.get(n).span.file,
                 tree.get(rhs).span.range.end()}
            );
            type_alias_symbols_.insert(alias);
            publish_type(n, type);
            return;
        }
        if (s == "explicit-instantiation")
        {
            if (body
                || (scopes_.parent(scope)
                    && !namespace_scopes_.contains(scope)))
            {
                fail(
                    Error::Type,
                    "explicit instantiation requires namespace scope"
                );
            }
            bool is_extern = false;
            for (auto tok : tree.tokens(n, opt_.max_region_nodes))
            {
                if (tree.get(tok).token == Token::KwExtern)
                {
                    is_extern = true;
                    break;
                }
            }

            struct SuppressBodyGuard
            {
                Session& s;
                bool     old;

                ~SuppressBodyGuard()
                {
                    s.suppress_template_body_ = old;
                }
            } suppress_body{*this, suppress_template_body_};

            if (is_extern)
            {
                suppress_template_body_ = true;
            }
            auto raw = tree.direct(n, "declaration");
            if (!raw)
            {
                fail(Error::Conflict, "explicit instantiation declaration");
            }
            auto decl       = unwrap_decl(tree, raw);
            auto standalone = tree.direct(decl, "standalone-type-declaration");
            auto el = standalone
                          ? tree.direct(standalone, "elaborated-type-specifier")
                          : NodeId{};
            if (!el)
            {
                auto sp = tree.direct(decl, "decl-specifier-seq"),
                     il = tree.direct(decl, "init-declarator-list");
                if (!sp || !il)
                {
                    fail(
                        Error::Unsupported,
                        "only class or function explicit instantiation "
                        "supported"
                    );
                }
                auto spec  = specifiers(tree, sp, scope);
                auto items = tree.collect(il, "init-declarator", 2);
                if (items.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "single explicit function instantiation required"
                    );
                }
                auto dn = tree.direct(items[0], "declarator");
                if (!dn)
                {
                    fail(
                        Error::Conflict,
                        "missing explicit instantiation declarator"
                    );
                }
                auto sids = tree.collect(
                    dn,
                    "simple-template-id",
                    opt_.max_region_nodes
                );
                std::string                      fname;
                std::vector<templates::Argument> eargs;
                if (!sids.empty())
                {
                    auto sid = sids.front();
                    for (auto c : sids)
                    {
                        if (tree.get(c).span.range.length
                            > tree.get(sid).span.range.length)
                        {
                            sid = c;
                        }
                    }
                    fname = tree.identifier(tree.simple_identifier(
                        tree.direct(sid, "template-name")
                    ));
                    eargs = explicit_template_arguments(tree, sid, scope);
                }
                else
                {
                    auto dids = tree.collect(
                        dn,
                        "declarator-id",
                        opt_.max_region_nodes
                    );
                    if (dids.empty())
                    {
                        fail(
                            Error::Conflict,
                            "missing explicit instantiation name"
                        );
                    }
                    fname =
                        tree.identifier(tree.simple_identifier(dids.front()));
                }
                auto found = lookup(scope, fname, tree.get(n).span.range.begin);
                require(found.status);
                std::vector<Expr> args;
                for (auto pq : tree.collect(dn, "parameters-and-qualifiers", 4))
                {
                    for (auto pd : tree.collect(
                             pq,
                             "parameter-declaration",
                             opt_.templates.arguments
                         ))
                    {
                        auto psp = tree.direct(pd, "decl-specifier-seq");
                        if (!psp)
                        {
                            continue;
                        }
                        auto pspec = specifiers(tree, psp, scope);
                        auto pdn   = tree.direct(pd, "declarator");
                        if (!pdn)
                        {
                            pdn = tree.direct(pd, "abstract-declarator");
                        }
                        auto pdec = declarator(
                            tree,
                            pdn,
                            pspec.type,
                            scope,
                            false,
                            true,
                            false
                        );
                        if (!types_.is_void(pdec.type))
                        {
                            args.push_back({pdec.type, Category::PRValue});
                        }
                    }
                    break;
                }
                bool ok = false;
                for (auto sym : found.symbols)
                {
                    if (!ast_function_templates_.contains(sym)
                        && !function_templates_.contains(sym))
                    {
                        continue;
                    }
                    try
                    {
                        (void)instantiate_function(sym, args, eargs);
                        ok = true;
                        break;
                    }
                    catch (Failure const&)
                    {}
                }
                if (!ok)
                {
                    fail(
                        Error::Type,
                        "no matching function template for explicit "
                        "instantiation"
                    );
                }
                publish_type(n, spec.type);
                return;
            }
            if (tree.direct(el, "attribute-specifier-seq"))
            {
                fail(
                    Error::Unsupported,
                    "only class explicit instantiation definitions supported"
                );
            }
            auto id = tree.direct(el, "simple-template-id");
            if (!id)
            {
                fail(
                    Error::Type,
                    "explicit class instantiation requires a template-id"
                );
            }
            auto qualifier = tree.direct(el, "nested-name-specifier");
            auto sym       = type_template_symbol(tree, id, scope, qualifier);
            if (!record_templates_.contains(sym)
                && !ast_class_templates_.contains(sym))
            {
                fail(
                    Error::Unsupported,
                    "explicit instantiation requires a class template"
                );
            }
            auto owner = scopes_.get(sym).declaring_scope;
            if (!qualifier && owner != scope)
            {
                fail(
                    Error::Type,
                    "unqualified explicit instantiation outside template "
                    "namespace"
                );
            }
            if (qualifier)
            {
                while (owner && owner != scope)
                {
                    owner = scopes_.parent(owner);
                }
                if (!owner)
                {
                    fail(
                        Error::Type,
                        "explicit instantiation outside enclosing namespace"
                    );
                }
            }
            auto type   = instantiate_type(tree, id, scope, qualifier);
            auto record = types_.record(type);
            if (!record)
            {
                fail(Error::Conflict, "missing class instantiation");
            }
            auto ts = tree.tokens(el, opt_.max_region_nodes);
            if (ts.empty()
                || (tree.spelling(ts.front()) == "union") != record->is_union)
            {
                fail(Error::Type, "explicit instantiation class-key mismatch");
            }
            if (!is_extern && !explicit_record_instances_.insert(type).second)
            {
                fail(
                    Error::Type,
                    "duplicate explicit instantiation definition"
                );
            }
            publish_type(id, type);
            publish_type(n, type);
            return;
        }
        if (s == "template-declaration" || s == "explicit-specialization")
        {
            if (body)
            {
                fail(Error::Type, "template declaration in block scope");
            }
            alias_template(tree, n, scope, s == "explicit-specialization");
            return;
        }
        if (s == "nodeclspec-function-declaration")
        {
            if (body)
            {
                fail(
                    Error::Type,
                    "nodeclspec function declaration not permitted in block "
                    "scope"
                );
            }
            auto decl = tree.direct(n, "declarator");
            if (!decl)
            {
                fail(
                    Error::Conflict,
                    "nodeclspec declaration missing declarator"
                );
            }
            auto qids = tree.collect(decl, "qualified-id", 2);
            if (qids.empty())
            {
                fail(
                    Error::Type,
                    "free function declaration requires a return type"
                );
            }
            auto ts = tree.tokens(qids.front(), 16);
            if (ts.size() < 3 || tree.get(ts[0]).token != Token::Identifier
                || tree.get(ts[1]).token != Token::ScopeResolution)
            {
                fail(Error::Type, "invalid nodeclspec qualified declarator");
            }
            auto found = lookup(
                scope,
                tree.identifier(ts[0]),
                tree.get(ts[0]).span.range.begin
            );
            if (found.status != Status::Valid || found.symbols.size() != 1
                || scopes_.get(found.symbols.front()).kind != NameKind::Type
                || !types_.record(scopes_.get(found.symbols.front()).type))
            {
                fail(
                    Error::Type,
                    "nodeclspec qualifier must name a class type"
                );
            }
            publish_type(n, scopes_.get(found.symbols.front()).type);
            return;
        }
        if (s == "function-definition")
        {
            if (body)
            {
                fail(Error::Type, "function definition in block scope");
            }
            auto sp   = tree.direct(n, "decl-specifier-seq"),
                 decl = tree.direct(n, "declarator"),
                 fn   = tree.direct(n, "function-body");
            if (!decl || !fn)
            {
                fail(Error::Unsupported, "special function definition");
            }
            {
                std::vector<AstTemplateParam> ab_params;
                if (auto pqs =
                        tree.collect(decl, "parameters-and-qualifiers", 4);
                    !pqs.empty())
                {
                    for (auto pd : tree.collect(
                             pqs.front(),
                             "parameter-declaration",
                             opt_.templates.arguments
                         ))
                    {
                        auto psp      = tree.direct(pd, "decl-specifier-seq");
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
                            AstTemplateParam param{};
                            param.kind   = templates::ArgKind::Type;
                            param.syntax = pd;
                            param.token  = pd;
                            param.name =
                                "$ab" + std::to_string(ab_params.size());
                            if (auto tcs =
                                    tree.collect(psp, "type-constraint", 8);
                                !tcs.empty())
                            {
                                param.type_constraint = tcs.front();
                            }
                            ab_params.push_back(std::move(param));
                        }
                    }
                }
                if (!ab_params.empty())
                {
                    auto names = tree.collect(
                        decl,
                        "declarator-id",
                        opt_.max_region_nodes
                    );
                    if (names.empty())
                    {
                        fail(
                            Error::Type,
                            "abbreviated function template missing name"
                        );
                    }
                    std::string fname;
                    if (auto ops = tree.collect(
                            names.front(),
                            "operator-function-id",
                            2
                        );
                        !ops.empty())
                    {
                        auto ots = tree.tokens(ops.front(), 8);
                        fname    = "operator";
                        for (std::size_t oi = 1; oi < ots.size(); ++oi)
                        {
                            fname += tree.spelling(ots[oi]);
                        }
                    }
                    else
                    {
                        fname = tree.identifier(
                            tree.simple_identifier(names.front())
                        );
                    }
                    auto        file = tree.get(n).span.file;
                    Declaration d{
                        fname,
                        NameKind::Template,
                        types_.nominal(TypeKind::Dependent, n),
                        n,
                        file,
                        std::max(
                            tree.get(n).span.range.end(),
                            scopes_.watermark_of(scope)
                        )
                    };
                    d.function_template = true;
                    auto sym            = scopes_.declare(scope, std::move(d));
                    if (files_.at(file).active_consteval) immediate_functions_.insert(sym);
                    ast_function_templates_.emplace(
                        sym,
                        AstFunctionTemplate{
                            n,
                            n,
                            fn,
                            NodeId{},
                            tree.direct(n, "requires-clause"),
                            scope,
                            file,
                            std::move(ab_params)
                        }
                    );
                    register_template_entity(sym, n.slot);
                    template_environments_.try_emplace(sym, scope.slot);
                    return;
                }
            }
            if (auto dids =
                    tree.collect(decl, "declarator-id", opt_.max_region_nodes);
                !dids.empty())
            {
                auto        did     = dids.front();
                auto        qts     = tree.tokens(did, 64);
                std::size_t last_sr = qts.size();
                for (std::size_t i = 0; i < qts.size(); ++i)
                {
                    if (tree.get(qts[i]).token == Token::ScopeResolution)
                    {
                        last_sr = i;
                    }
                }
                if (last_sr < qts.size())
                {
                    std::vector<std::string> qnames;
                    bool                     leading_abs =
                        (last_sr > 0
                         && tree.get(qts[0]).token == Token::ScopeResolution);
                    for (std::size_t i = 0; i < last_sr; ++i)
                    {
                        if (tree.get(qts[i]).token == Token::Identifier)
                        {
                            qnames.push_back(tree.identifier(qts[i]));
                        }
                        else if (
                            tree.get(qts[i]).token != Token::ScopeResolution
                        )
                        {
                            qnames.clear();
                            break;
                        }
                    }
                    if (!qnames.empty())
                    {
                        auto qr = qualified_lookup(
                            scope,
                            qnames,
                            tree.get(did).span.range.begin,
                            leading_abs
                        );
                        if (qr.status == Status::Valid && qr.symbols.size() == 1
                            && scopes_.get(qr.symbols.front()).kind
                                   == NameKind::Type
                            && scopes_.get(qr.symbols.front()).type)
                        {
                            auto owner_type = types_.unqualify(
                                scopes_.get(qr.symbols.front()).type
                            );
                            (void)ensure_complete_record(owner_type);
                            if (auto* orec = types_.record(owner_type);
                                orec
                                && nominal_scopes_.contains(
                                    types_.get(owner_type).entity
                                ))
                            {
                                auto owner_ent = types_.get(owner_type).entity;
                                auto owner_members =
                                    nominal_scopes_.at(owner_ent);
                                compile_out_of_line_member(
                                    tree,
                                    n,
                                    owner_type,
                                    scopes_.get(qr.symbols.front()).name,
                                    owner_members,
                                    cpp_linkage,
                                    c_linkage
                                );
                                return;
                            }
                        }
                    }
                }
            }
            if (!sp)
            {
                fail(Error::Unsupported, "special function definition");
            }
            auto spec = specifiers(tree, sp, scope);
            if (cpp_linkage && (spec.static_ || spec.external))
            {
                fail(
                    Error::Unsupported,
                    "storage specifier under explicit language linkage"
                );
            }
            if (c_linkage)
            {
                spec.c_linkage = true;
            }
            bool auto_return = spec.automatic;
            if (spec.automatic)
            {
                if (spec.cv != CV::None
                    && tree.collect(decl, "trailing-return-type", 2).size()
                           == 1)
                {
                    fail(
                        Error::Unsupported,
                        "cv-qualified trailing return type"
                    );
                }
                spec.type = types_.qualify(
                    types_.nominal(TypeKind::Dependent, n),
                    spec.cv
                );
                spec.automatic = false;
            }
            auto attr      = tree.direct(n, "attribute-specifier-seq"),
                 contracts = tree.direct(n, "function-contract-specifier-seq");
            auto aflags = attributes(tree, attr, AttrPosition::Function, scope);
            spec.always_inline |= aflags.always_inline;
            spec.prefer_constant |= aflags.comptime;
            spec.dllimport |= aflags.dllimport;
            spec.dllexport |= aflags.dllexport;
            for (auto kid : tree.kids(n))
            {
                auto q = tree.unwrap_optional(kid);
                if (q != sp && q != decl && q != fn && q != attr
                    && q != contracts)
                {
                    fail(
                        Error::Unsupported,
                        "function constraints/contracts not yet lowered"
                    );
                }
            }
            auto dec = declarator(
                tree,
                decl,
                spec.type,
                scope,
                auto_return,
                false,
                true
            );
            if (aflags.msabi)
                dec.type = types_.microsoft_abi(dec.type);
            auto Symbol = function(tree, n, dec, spec, fn, scope);
            if (aflags.ray_export && !spec.constant && !spec.immediate
                && !spec.prefer_constant)
            {
                auto& Unit = files_.at(tree.get(n).span.file);
                if (scope != Unit.scope || spec.static_)
                    fail(Error::Type, "Ray functions require external file scope");
                Unit.module.exports.insert(Symbol);
                type_attributes_[scopes_.get(Symbol).syntax] = aflags;
            }
            return;
        }
        if (s == "simple-declaration")
        {
            if (auto sb = tree.direct(n, "structured-binding-declaration"))
            {
                if (cpp_linkage || c_linkage)
                {
                    fail(
                        Error::Unsupported,
                        "structured bindings under language linkage"
                    );
                }
                structured_binding(
                    tree,
                    sb,
                    tree.direct(n, "initializer"),
                    scope,
                    body
                );
                return;
            }
            auto sp   = tree.direct(n, "decl-specifier-seq"),
                 list = tree.direct(n, "init-declarator-list");
            if (!sp || !list)
            {
                if (cpp_linkage)
                {
                    fail(
                        Error::Unsupported,
                        "non-function declaration under explicit linkage"
                    );
                }
                auto standalone = tree.direct(n, "standalone-type-declaration");
                auto standalone_attr =
                    tree.direct(n, "attribute-specifier-seq");
                if (!standalone)
                {
                    fail(
                        Error::Unsupported,
                        "unsupported standalone declaration"
                    );
                }
                auto type_flags = attributes(
                    tree,
                    standalone_attr,
                    AttrPosition::Standalone,
                    scope
                );
                auto k = tree.kids(standalone);
                if (k.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "friend declaration needs class access rules"
                    );
                }
                auto   q    = k.front();
                auto   kind = tree.get(q).symbol;
                TypeId st_ty{};
                type_flags.strict = files_.at(tree.get(n).span.file).active_consteval;
                if (type_flags.ray_export && kind != "class-specifier")
                    fail(Error::Type, "nextos_ray_export requires a class definition");
                if (type_flags.ray_export || type_flags.strict || type_flags.comptime || type_flags.novtable || type_flags.always_inline)
                {
                    if (kind != "class-specifier" && !(kind == "enum-specifier"
                        && !type_flags.novtable && !type_flags.always_inline))
                        fail(Error::Type, "invalid Luna attribute for this type");
                    type_attributes_[q] = type_flags;
                }
                if (kind == "class-specifier")
                {
                    st_ty = record_declaration(tree, q, scope);
                    auto Attr = type_attributes_.find(q);
                    if (Attr != type_attributes_.end() && Attr->second.ray_export)
                    {
                        auto& Unit = files_.at(tree.get(n).span.file);
                        auto Head = tree.direct(q, "class-head");
                        auto Name = tree.direct(Head, "class-head-name");
                        if (!Name || scope != Unit.scope)
                            fail(Error::Type, "Ray classes require a file-scope name");
                        auto Id = tree.identifier(tree.simple_identifier(Name));
                        auto Symbols = scopes_.existing(scope, Id);
                        for (auto Sym : Symbols)
                        {
                            if (scopes_.get(Sym).type == st_ty)
                                Unit.module.exports.insert(Sym);
                        }
                        type_attributes_[types_.get(st_ty).entity] = Attr->second;
                    }
                }
                else if (kind == "enum-specifier")
                {
                    st_ty = enum_declaration(tree, q, scope);
                    if (type_flags.comptime)
                        preferred_types_.insert(types_.get(st_ty).entity);
                    if (type_flags.strict)
                        comptime_types_.insert(types_.get(st_ty).entity);
                }
                else if (kind == "elaborated-type-specifier")
                {
                    st_ty = elaborated(tree, q, scope, true);
                }
                else
                {
                    fail(Error::Unsupported, "standalone type declaration");
                }
                if (standalone_attr && st_ty)
                {
                    auto ch_head = tree.direct(q, "class-head");
                    auto ch_name = ch_head
                                       ? tree.direct(ch_head, "class-head-name")
                                       : NodeId{};
                    auto st_tok =
                        ch_name ? tree.simple_identifier(ch_name) : NodeId{};
                    if (st_tok)
                    {
                        auto ex =
                            scopes_.existing(scope, tree.identifier(st_tok));
                        if (ex.size() == 1)
                        {
                            for (auto as : tree.collect(
                                     standalone_attr,
                                     "attribute-specifier",
                                     opt_.max_region_nodes
                                 ))
                            {
                                if (auto nit = node_annotations_.find(as);
                                    nit != node_annotations_.end())
                                {
                                    for (auto& av : nit->second)
                                    {
                                        symbol_annotations_[ex[0]].push_back(
                                            av
                                        );
                                    }
                                }
                            }
                        }
                    }
                }
                return;
            }
            auto attr = tree.direct(n, "attribute-specifier-seq");
            for (auto kid : tree.kids(n))
            {
                auto q = tree.unwrap_optional(kid);
                if (q != sp && q != list && q != attr
                    && !(
                        tree.get(q).leaf()
                        && tree.get(q).token == Token::Semicolon
                    ))
                {
                    fail(
                        Error::Unsupported,
                        "declaration modifiers not yet lowered"
                    );
                }
            }
            auto deduced = deduced_class_spec(tree, sp, list, scope, body);
            auto spec    = deduced ? *deduced : specifiers(tree, sp, scope);
            if (cpp_linkage && (spec.static_ || spec.external))
            {
                fail(
                    Error::Unsupported,
                    "storage specifier under explicit language linkage"
                );
            }
            if (c_linkage)
            {
                spec.c_linkage = true;
            }
            auto items = tree.collect(list, "init-declarator");
            TypeId common_auto{};
            for (auto item : items)
            {
                auto dec_node = tree.direct(item, "declarator"),
                     init     = tree.direct(item, "initializer");
                if (!dec_node)
                {
                    fail(Error::Conflict, "missing declarator");
                }
                for (auto kid : tree.kids(item))
                {
                    auto q = tree.unwrap_optional(kid);
                    if (q != dec_node && q != init)
                    {
                        fail(
                            Error::Unsupported,
                            "declarator constraints/contracts not yet lowered"
                        );
                    }
                }
                auto base = spec.automatic
                                ? types_.nominal(TypeKind::Dependent, item)
                                : spec.type;
                bool infer_array_bound = false;
                if (init && !spec.typedef_)
                {
                    auto dt = tree.tokens(dec_node, opt_.max_region_nodes);
                    for (std::size_t i = 1; i < dt.size(); ++i)
                    {
                        if (tree.get(dt[i - 1]).token == Token::LeftBracket
                            && tree.get(dt[i]).token == Token::RightBracket)
                        {
                            infer_array_bound = true;
                            break;
                        }
                    }
                }
                auto dec = declarator(
                    tree,
                    dec_node,
                    base,
                    scope,
                    spec.automatic,
                    infer_array_bound,
                    !body && !spec.typedef_
                );
                if (cpp_linkage
                    && (spec.typedef_
                        || types_.get(dec.type).kind != TypeKind::Function))
                {
                    fail(
                        Error::Unsupported,
                        "non-function declaration under explicit linkage"
                    );
                }
                auto aflags = attributes(
                    tree,
                    attr,
                    types_.get(dec.type).kind == TypeKind::Function
                            && !spec.typedef_
                        ? AttrPosition::Function
                        : AttrPosition::Declaration,
                    scope
                );
                spec.always_inline |= aflags.always_inline;
                spec.prefer_constant |= aflags.comptime;
                spec.dllimport |= aflags.dllimport;
                spec.dllexport |= aflags.dllexport;
                if (aflags.msabi)
                    dec.type = types_.microsoft_abi(dec.type);
                auto actual_spec = spec;
                if (spec.automatic
                    && types_.get(dec.type).kind == TypeKind::Function
                    && tree.collect(dec_node, "trailing-return-type", 2).size()
                           == 1)
                {
                    if (spec.cv != CV::None || init)
                    {
                        fail(
                            Error::Type,
                            "invalid trailing return declaration"
                        );
                    }
                    actual_spec.automatic = false;
                }
                if (spec.typedef_)
                {
                    if (annotation_)
                    {
                        fail(
                            Error::Unsupported,
                            "local typedef template instantiation annotations"
                        );
                    }
                    if (init || spec.constant || spec.immediate
                        || spec.constinit_ || spec.automatic || !dec.name_token)
                    {
                        fail(Error::Type, "invalid typedef");
                    }
                    auto t     = dec.name_token;
                    auto alias = scopes_.declare(
                        scope,
                        {tree.identifier(t),
                         NameKind::Type,
                         dec.type,
                         item,
                         tree.get(t).span.file,
                         tree.get(t).span.range.end()}
                    );
                    type_alias_symbols_.insert(alias);
                    publish_type(item, dec.type);
                }
                else if (types_.get(dec.type).kind == TypeKind::Function)
                {
                    if (init || body)
                    {
                        fail(
                            Error::Unsupported,
                            "block function or function initializer"
                        );
                    }
                    function(tree, item, dec, actual_spec, {}, scope);
                }
                else
                {
                    variable(tree, item, dec, spec, init, scope, body);
                    if (spec.automatic && items.size() > 1)
                    {
                        if (dec.type != base)
                            fail(Error::Unsupported, "compound declarators with shared auto");
                        auto ids = scopes_.existing(scope, tree.identifier(dec.name_token));
                        if (ids.empty())
                            fail(Error::Conflict, "missing auto declaration");
                        auto actual = scopes_.get(ids.back()).type;
                        if (common_auto && common_auto != actual)
                            fail(Error::Type, "inconsistent deduction for auto");
                        common_auto = actual;
                    }
                }
            }
            return;
        }
        fail(Error::Unsupported, "unimplemented declaration production");
    }

    void Session::compile_out_of_line_member(
        Tree&              tree,
        NodeId             n,
        TypeId             owner_type,
        std::string const& owner_name,
        ScopeId            owner_members,
        bool               cpp_linkage,
        bool               c_linkage
    )
    {
        auto sp   = tree.direct(n, "decl-specifier-seq"),
             decl = tree.direct(n, "declarator"),
             fn   = tree.direct(n, "function-body");
        if (!decl || !fn)
        {
            fail(Error::Unsupported, "special function definition");
        }
        auto owner_ent = types_.get(owner_type).entity;
        auto dids = tree.collect(decl, "declarator-id", opt_.max_region_nodes);
        if (dids.empty())
        {
            fail(
                Error::Unsupported,
                "out-of-line member definition missing declarator-id"
            );
        }
        auto        qts     = tree.tokens(dids.front(), 64);
        std::size_t last_sr = qts.size();
        for (std::size_t i = 0; i < qts.size(); ++i)
        {
            if (tree.get(qts[i]).token == Token::ScopeResolution)
            {
                last_sr = i;
            }
        }
        if (last_sr >= qts.size())
        {
            fail(
                Error::Unsupported,
                "out-of-line member definition missing scope qualifier"
            );
        }
        auto pqs = tree.collect(
            decl,
            "parameters-and-qualifiers",
            opt_.max_region_nodes
        );
        if (pqs.empty())
        {
            fail(
                Error::Unsupported,
                "out-of-line member definition missing parameter list"
            );
        }
        auto                pq = pqs.front();
        std::vector<NodeId> tail;
        for (std::size_t i = last_sr + 1; i < qts.size(); ++i)
        {
            tail.push_back(qts[i]);
        }
        if (tail.size() == 1 && tree.get(tail[0]).token == Token::Identifier
            && tree.identifier(tail[0]) == owner_name)
        {
            bool c_const = false, c_imm = false;
            if (sp)
            {
                for (auto t : tree.tokens(sp, 16))
                {
                    auto k = tree.get(t).token;
                    if (k == Token::KwConstexpr)
                    {
                        c_const = true;
                    }
                    else if (k == Token::KwConsteval)
                    {
                        c_const = true;
                        c_imm   = true;
                    }
                    else if (k != Token::KwInline && k != Token::KwExplicit)
                    {
                        fail(
                            Error::Unsupported,
                            "out-of-line constructor specifier"
                        );
                    }
                }
            }
            auto dec = declarator(
                tree,
                decl,
                types_.builtin(Builtin::Void),
                owner_members,
                false,
                false,
                true
            );
            auto& dsig = types_.get(dec.type);
            auto  oit  = record_operations_.find(owner_ent);
            if (oit != record_operations_.end())
            {
                for (auto& cm : oit->second.constructors)
                {
                    if (cm.copy || cm.move || cm.body != SpecialBody::Compound)
                    {
                        continue;
                    }
                    Tree cm_tree(
                        *graph_,
                        graph_->info(cm.syntax).file,
                        opt_.max_region_nodes
                    );
                    if (cm_tree.direct(cm.syntax, "function-body"))
                    {
                        continue;
                    }
                    if (types_.get(cm.signature).parameters == dsig.parameters)
                    {
                        SpecialSource src{
                            n,
                            decl,
                            fn,
                            tail[0],
                            cm.access,
                            false,
                            c_const || cm.constant,
                            SpecialBody::Compound,
                            cm.explicit_,
                            false,
                            std::move(dec),
                            cm.function
                        };
                        (void)c_imm;
                        compile_special(tree, src, owner_type, owner_members);
                        return;
                    }
                }
            }
            fail(
                Error::Type,
                "no matching constructor declaration for out-of-line definition"
            );
        }
        if (!sp)
        {
            fail(Error::Unsupported, "special function definition");
        }
        auto spec = specifiers(tree, sp, owner_members);
        if (cpp_linkage && (spec.static_ || spec.external))
        {
            fail(
                Error::Unsupported,
                "storage specifier under explicit language linkage"
            );
        }
        if (c_linkage)
        {
            spec.c_linkage = true;
        }
        bool auto_return = spec.automatic;
        if (spec.automatic)
        {
            if (spec.cv != CV::None
                && tree.collect(decl, "trailing-return-type", 2).size() == 1)
            {
                fail(Error::Unsupported, "cv-qualified trailing return type");
            }
            spec.type =
                types_.qualify(types_.nominal(TypeKind::Dependent, n), spec.cv);
            spec.automatic = false;
        }
        auto attr      = tree.direct(n, "attribute-specifier-seq"),
             contracts = tree.direct(n, "function-contract-specifier-seq");
        auto aflags =
            attributes(tree, attr, AttrPosition::Function, owner_members);
        spec.dllimport |= aflags.dllimport;
        spec.dllexport |= aflags.dllexport;
        for (auto kid : tree.kids(n))
        {
            auto q = tree.unwrap_optional(kid);
            if (q != sp && q != decl && q != fn && q != attr && q != contracts)
            {
                fail(
                    Error::Unsupported,
                    "function constraints/contracts not yet lowered"
                );
            }
        }
        CV   mcv  = CV::None;
        char mref = 0;
        if (auto quals = tree.direct(pq, "cv-qualifier-seq"))
        {
            for (auto t : tree.tokens(quals, 4))
            {
                if (tree.spelling(t) != "const" || mcv != CV::None)
                {
                    fail(
                        Error::Unsupported,
                        "volatile or duplicate member function qualifier"
                    );
                }
                mcv = CV::Const;
            }
        }
        if (auto q = tree.direct(pq, "ref-qualifier"))
        {
            auto v = tree.single_spelling(q);
            if (v != "&" && v != "&&")
            {
                fail(Error::Unsupported, "unsupported ref qualifier");
            }
            mref = v == "&" ? '&' : 'r';
        }
        std::string mname;
        NodeId      mtok{};
        if (!tail.empty() && tree.get(tail[0]).token == Token::KwOperator)
        {
            mname = "operator";
            for (std::size_t i = 1; i < tail.size(); ++i)
            {
                mname += tree.spelling(tail[i]);
            }
            mtok = tail[0];
        }
        else if (
            tail.size() == 1 && tree.get(tail[0]).token == Token::Identifier
        )
        {
            mname = tree.identifier(tail[0]);
            mtok  = tail[0];
        }
        else
        {
            fail(
                Error::Unsupported,
                "unsupported out-of-line member function name"
            );
        }
        Decl dec;
        {
            MethodDeclaratorContext mguard(*this, mtok, pq);
            dec = declarator(
                tree,
                decl,
                spec.type,
                owner_members,
                auto_return,
                false,
                true
            );
        }
        auto& msig = types_.get(dec.type);
        if (auto mit = record_methods_.find(owner_ent);
            mit != record_methods_.end())
        {
            for (auto& rm : mit->second)
            {
                if (rm.name != mname || rm.cv != mcv || rm.ref != mref
                    || rm.deleted || rm.body)
                {
                    continue;
                }
                if (types_.get(rm.declaration.type).parameters
                    == msig.parameters)
                {
                    rm.syntax      = n;
                    rm.body        = fn;
                    rm.name_token  = dec.name_token;
                    rm.declaration = std::move(dec);
                    rm.constant |= (spec.constant || spec.immediate);
                    rm.immediate |= spec.immediate;
                    compile_method(tree, rm, owner_type, owner_members);
                    return;
                }
            }
        }
        fail(
            Error::Type,
            "no matching member function declaration for out-of-line definition"
        );
    }

    void Session::issue(st::SourceSpan span, Failure const& f)
    {
        if (issues_.size() >= opt_.max_issues)
        {
            fail(Error::Budget, "semantic issue budget");
        }
        st::SourceSpan eff_span = span;
        if (f.span().valid())
        {
            eff_span = {
                st::FileId{graph_->session(), f.span().file},
                {f.span().begin, f.span().length}
            };
        }
        else if (!diag_stack_.empty() && diag_stack_.back().span.valid())
        {
            auto& bsp = diag_stack_.back().span;
            if (!eff_span.file || bsp.file != eff_span.file.slot
                || bsp.begin >= eff_span.range.begin)
            {
                eff_span = {
                    st::FileId{graph_->session(), bsp.file},
                    {bsp.begin, bsp.length}
                };
            }
        }
        std::vector<DiagTraceEntry> merged_trace;
        auto                        add_frame = [&](DiagTraceEntry const& frame)
        {
            if (merged_trace.size() >= 16
                || (frame.span.valid() && frame.span == to_diag_span(eff_span))
                || std::ranges::any_of(
                    merged_trace,
                    [&](auto const& prev)
                    {
                        return prev.span == frame.span
                               && prev.message == frame.message;
                    }
                ))
            {
                return;
            }
            merged_trace.push_back(frame);
        };
        for (auto const& frame : f.trace())
        {
            add_frame(frame);
        }
        for (auto const& frame : diag_stack_ | std::views::reverse)
        {
            add_frame(frame);
        }
        for (auto const& frame : last_unwind_trace_)
        {
            add_frame(frame);
        }
        last_unwind_trace_.clear();
        auto code = classify_failure(f.code(), f.what(), f.diag_code());
        issues_.push_back(
            {status(f.code()),
             f.code(),
             eff_span,
             f.what(),
             static_cast<std::uint32_t>(code),
             merged_trace}
        );
        if (opt_.deliver_diagnostics)
        {
            try
            {
                auto msg = diagnostics::DiagnosticEngineMessageProps::Make(
                    code,
                    opt_.language
                );
                auto req = st::MakeStreamingDiagnostic(
                    *graph_,
                    eff_span,
                    msg,
                    {.filename = file_name_of(eff_span.file)}
                );
                std::string_view detail = f.what();
                if (code == diagnostics::ErrorCode::DeclarationStaticAssertionFailed)
                {
                    if (detail == "static assertion failed")
                        detail = "condition evaluated to false";
                    else if (detail.starts_with("static assertion failed: "))
                        detail.remove_prefix(std::string_view("static assertion failed: ").size());
                }
                populate_request(req, code, detail);
                for (auto const& tf : merged_trace)
                {
                    diagnostics::DiagnosticTraceFrame frame{};
                    frame.kind =
                        tf.message.find("instantiation") != std::string::npos
                            ? diagnostics::DiagnosticTraceKind::
                                  TemplateInstantiation
                            : diagnostics::DiagnosticTraceKind::Other;
                    frame.description = tf.message;
                    if (tf.span.valid())
                    {
                        auto fid = st::FileId{graph_->session(), tf.span.file};
                        frame.range.filename = file_name_of(fid);
                        auto src             = graph_->source(fid);
                        auto r = ast::ByteRange{tf.span.begin, tf.span.length};
                        if (r.fits(src.size()))
                        {
                            auto bp           = src.position(r.begin);
                            auto ep           = src.position(r.end());
                            frame.range.begin = r.begin;
                            frame.range.end   = r.end();
                            constexpr auto u32m =
                                std::numeric_limits<std::uint32_t>::max();
                            frame.range.line = static_cast<std::uint32_t>(
                                std::min<std::uint64_t>(bp.row, u32m)
                            );
                            frame.range.column = static_cast<std::uint32_t>(
                                std::min<std::uint64_t>(bp.column, u32m)
                            );
                            frame.range.end_line = static_cast<std::uint32_t>(
                                std::min<std::uint64_t>(ep.row, u32m)
                            );
                            frame.range.end_column = static_cast<std::uint32_t>(
                                std::min<std::uint64_t>(ep.column, u32m)
                            );
                        }
                    }
                    else
                    {
                        frame.range.filename = file_name_of(eff_span.file);
                    }
                    req.trace.push_back(std::move(frame));
                }
                auto& broker =
                    opt_.broker
                        ? *opt_.broker
                        : diagnostics::DiagnosticMessageBroker::Instance();
                (void)broker.Delivery(std::move(req)).get();
            }
            catch (...)
            { /* diagnostic transport failure never permits codegen */
            }
        }
    }
}  // namespace light::sema
