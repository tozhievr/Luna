// light::sema::Session - declaration specifiers, declarators, conversions and
// member lookup. Member definitions moved verbatim out of light.sema.cppm by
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

    Session::Spec Session::specifiers(
        Tree&   tree,
        NodeId  n,
        ScopeId scope,
        bool    member_virtual
    )
    {
        Depth d(*this);
        n = tree.unwrap_optional(n);
        if (!n)
        {
            fail(Error::Unsupported, "missing explicit type specifier");
        }
        // A compact LBMI specifier has one semantic child. Ordinary
        // productions also carry modifier and attribute slots. Resolve
        // named types at the use site, including packs and shadowing.
        auto const& spec = tree.get(n);
        if (spec.symbol == "decl-specifier-seq" && spec.children.size() == 1)
        {
            auto child = spec.children.front();
            auto const& core = tree.get(child);
            if (core.symbol == "named-type-core")
            {
                auto id = unique_syntax(tree, child, scope);
                if (active_packs_.contains(id))
                    fail(Error::Type, "unexpanded type parameter pack");
                auto const& decl = scopes_.get(id);
                if (decl.kind != NameKind::Type)
                    fail(Error::Type, "name is not a type");
                publish(child, st::Field(st::Facet::Binding), st::Value::node(decl.syntax));
                return {.type = types_.qualify(decl.type, CV::None)};
            }
            switch (core.token)
            {
                case Token::KwInt:
                case Token::KwSigned:   return {.type = types_.builtin(Builtin::Int)};
                case Token::KwUnsigned: return {.type = types_.builtin(Builtin::UInt)};
                case Token::KwLong:     return {.type = types_.builtin(Builtin::Long)};
                case Token::KwShort:    return {.type = types_.builtin(Builtin::Short)};
                case Token::KwChar:     return {.type = types_.builtin(Builtin::Char)};
                case Token::KwBool:     return {.type = types_.builtin(Builtin::Bool)};
                case Token::KwFloat:    return {.type = types_.builtin(Builtin::Float)};
                case Token::KwDouble:   return {.type = types_.builtin(Builtin::Double)};
                case Token::KwVoid:     return {.type = types_.builtin(Builtin::Void)};
                default: break;
            }
        }
        Spec                   out;
        std::vector<ByteRange> attr_ranges;
        for (auto aseq :
             tree.collect(n, "attribute-specifier-seq", opt_.max_region_nodes))
        {
            attr_ranges.push_back(tree.get(aseq).span.range);
            auto af = attributes(tree, aseq, AttrPosition::Declaration, scope);
            out.prefer_constant |= af.comptime;
            out.dllimport |= af.dllimport;
            out.dllexport |= af.dllexport;
        }
        auto in_attr = [&](ByteRange tr)
        {
            for (auto ar : attr_ranges)
            {
                if (tr.begin >= ar.begin && tr.end() <= ar.end())
                {
                    return true;
                }
            }
            return false;
        };
        auto spliced =
            tree.collect(n, "splice-type-specifier", opt_.max_region_nodes);
        if (!spliced.empty())
        {
            if (spliced.size() != 1)
            {
                fail(Error::Unsupported, "multiple type splices");
            }
            auto sp   = spliced.front();
            auto part = tree.direct(sp, "splice-specifier"),
                 specialization =
                     tree.direct(sp, "splice-specialization-specifier");
            if (specialization)
            {
                part = tree.direct(specialization, "splice-specifier");
            }
            if (!part)
            {
                fail(Error::Conflict, "type splice shape");
            }
            auto r = splice(tree, part, scope);
            if (specialization)
            {
                if (r.kind != ReflectKind::Entity || !r.symbol
                    || scopes_.get(r.symbol).kind != NameKind::Template)
                {
                    fail(
                        Error::Type,
                        "splice specialization must designate a template"
                    );
                }
                out.type =
                    instantiate_type(tree, specialization, scope, {}, r.symbol);
                publish_type(specialization, out.type);
            }
            else
            {
                if (r.kind != ReflectKind::Type)
                {
                    fail(Error::Type, "type splice requires a reflected type");
                }
                out.type = r.type;
            }
            publish_type(sp, out.type);
            auto range = tree.get(sp).span.range;
            for (auto tok : tree.tokens(n, opt_.max_region_nodes))
            {
                auto tr = tree.get(tok).span.range;
                if (in_attr(tr)
                    || (tr.begin >= range.begin && tr.end() <= range.end()))
                {
                    continue;
                }
                auto text = tree.spelling(tok);
                if (text == "const" && !contains(out.cv, CV::Const))
                {
                    out.cv = merge(out.cv, CV::Const);
                }
                else if (text == "volatile" && !contains(out.cv, CV::Volatile))
                {
                    out.cv = merge(out.cv, CV::Volatile);
                }
                else if (text == "constexpr" && !out.constant)
                {
                    out.constant = true;
                }
                else if (text == "inline" && !out.inline_)
                {
                    out.inline_ = true;
                }
                else if (text == "static" && !out.static_)
                {
                    out.static_ = true;
                }
                else if (text == "extern" && !out.external)
                {
                    out.external = true;
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "unsupported type splice modifiers"
                    );
                }
            }
            out.type = types_.qualify(out.type, out.cv);
            return out;
        }
        auto indices =
            tree.collect(n, "pack-index-specifier", opt_.max_region_nodes);
        if (!indices.empty())
        {
            if (indices.size() != 1)
            {
                fail(Error::Unsupported, "nested pack-index type");
            }
            auto arg = indexed_pack(tree, indices[0], scope);
            if (arg.kind != templates::ArgKind::Type)
            {
                fail(Error::Type, "pack index does not name a type");
            }
            auto range = tree.get(indices[0]).span.range;
            for (auto tok : tree.tokens(n, opt_.max_region_nodes))
            {
                auto r = tree.get(tok).span.range;
                if (in_attr(r)
                    || (r.begin >= range.begin && r.end() <= range.end()))
                {
                    continue;
                }
                auto s = tree.spelling(tok);
                if (s == "const")
                {
                    out.cv = merge(out.cv, CV::Const);
                }
                else if (s == "volatile")
                {
                    out.cv = merge(out.cv, CV::Volatile);
                }
                else if (s == "constexpr")
                {
                    out.constant = true;
                }
                else if (s == "inline")
                {
                    out.inline_ = true;
                }
                else if (s == "static")
                {
                    out.static_ = true;
                }
                else if (s == "extern")
                {
                    out.external = true;
                }
                else
                {
                    fail(
                        Error::Unsupported,
                        "unsupported pack-index type modifiers"
                    );
                }
            }
            out.type = types_.qualify(arg.type, out.cv);
            return out;
        }
        bool has_inline_type_def =
            !tree.collect(n, "class-specifier", opt_.max_region_nodes).empty()
            || !tree.collect(n, "enum-specifier", opt_.max_region_nodes)
                    .empty();
        std::vector<ByteRange> dt_ranges;
        for (auto dt :
             tree.collect(n, "decltype-specifier", opt_.max_region_nodes))
        {
            dt_ranges.push_back(tree.get(dt).span.range);
        }
        auto in_decltype = [&](ByteRange r)
        {
            return std::ranges::any_of(
                dt_ranges,
                [&](ByteRange d)
                {
                    return r.begin >= d.begin && r.end() <= d.end();
                }
            );
        };
        // Handle `typename [qual::]Template<Args>::member` (dependent/qualified
        // member type of a template specialization).
        std::vector<ByteRange> raw_sid_ranges;
        for (auto sid :
             tree.collect(n, "simple-template-id", opt_.max_region_nodes))
        {
            auto r = tree.get(sid).span.range;
            if (!in_decltype(r) && !in_attr(r))
            {
                raw_sid_ranges.push_back(r);
            }
        }
        auto strictly_in_sid = [&](ByteRange r)
        {
            return std::ranges::any_of(
                raw_sid_ranges,
                [&](ByteRange s)
                {
                    return r.begin > s.begin && r.end() < s.end();
                }
            );
        };
        if (!has_inline_type_def)
        {
            if (auto tns = tree.collect(
                    n,
                    "typename-specifier",
                    opt_.max_region_nodes
                );
                !tns.empty())
            {
                NodeId tn{};
                for (auto c : tns)
                {
                    auto r = tree.get(c).span.range;
                    if (!in_decltype(r) && !in_attr(r) && !strictly_in_sid(r))
                    {
                        tn = c;
                        break;
                    }
                }
                if (tn)
                {
                    auto tn_sids = tree.collect(
                        tn,
                        "simple-template-id",
                        opt_.max_region_nodes
                    );
                    if (!tn_sids.empty())
                    {
                        // Pick leftmost top-level simple-template-id inside the
                        // typename-specifier
                        NodeId outer_sid{};
                        for (auto c : tn_sids)
                        {
                            auto cr     = tree.get(c).span.range;
                            bool nested = false;
                            for (auto o : tn_sids)
                            {
                                if (o == c)
                                {
                                    continue;
                                }
                                auto orng = tree.get(o).span.range;
                                if (orng.begin <= cr.begin
                                    && orng.end() >= cr.end())
                                {
                                    nested = true;
                                    break;
                                }
                            }
                            if (nested)
                            {
                                continue;
                            }
                            if (!outer_sid
                                || cr.begin
                                       < tree.get(outer_sid).span.range.begin)
                            {
                                outer_sid = c;
                            }
                        }
                        if (!outer_sid)
                        {
                            outer_sid = tn_sids.front();
                        }
                        auto tn_toks  = tree.tokens(tn, 256);
                        auto sid_end  = tree.get(outer_sid).span.range.end();
                        bool has_tail = false;
                        for (auto tk : tn_toks)
                        {
                            if (tree.get(tk).span.range.begin >= sid_end
                                && tree.get(tk).token == Token::Identifier)
                            {
                                has_tail = true;
                                break;
                            }
                        }
                        if (has_tail)
                        {
                            // Check optional leading namespace qualifier before
                            // outer_sid
                            NodeId qual{};
                            auto   sid_begin =
                                tree.get(outer_sid).span.range.begin;
                            std::vector<std::string> pre_names;
                            bool                     pre_abs = false;
                            for (auto tk : tn_toks)
                            {
                                auto r = tree.get(tk).span.range;
                                if (r.begin >= sid_begin)
                                {
                                    break;
                                }
                                if (tree.get(tk).token == Token::KwTypename)
                                {
                                    continue;
                                }
                                if (tree.get(tk).token == Token::ScopeResolution
                                    && pre_names.empty())
                                {
                                    pre_abs = true;
                                }
                                else if (
                                    tree.get(tk).token == Token::Identifier
                                )
                                {
                                    pre_names.push_back(tree.identifier(tk));
                                }
                            }
                            SymbolId tsym{};
                            if (!pre_names.empty())
                            {
                                auto tname_node =
                                    tree.direct(outer_sid, "template-name");
                                auto ttok =
                                    tname_node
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
                                        "undeclared qualified template in "
                                        "typename-specifier"
                                    );
                                }
                                tsym = fq.symbols.front();
                            }
                            TypeId base_ty = instantiate_type(
                                tree,
                                outer_sid,
                                scope,
                                qual,
                                tsym
                            );
                            TypeId cur_ty = types_.unqualify(base_ty);
                            auto   lookup_member_sym =
                                [&](TypeId             rec_ty,
                                    std::string const& mname) -> SymbolId
                            {
                                (void)ensure_complete_record(rec_ty);
                                auto& tv = types_.get(rec_ty);
                                if (tv.kind != TypeKind::Record)
                                {
                                    fail(
                                        Error::Type,
                                        "typename member lookup requires "
                                        "record type"
                                    );
                                }
                                auto ms_it = nominal_scopes_.find(tv.entity);
                                if (ms_it == nominal_scopes_.end())
                                {
                                    fail(
                                        Error::Type,
                                        "incomplete record in "
                                        "typename-specifier"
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
                                        rec_ty,
                                        [&](TypeId bt,
                                            std::span<std::uint32_t const>)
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
                                    fail_diag(
                                        Error::Type,
                                        0,
                                        "member type '" + mname
                                            + "' not found in template "
                                              "specialization",
                                        to_diag_span(tree, tn)
                                    );
                                }
                                return found.symbols.front();
                            };
                            ast::ByteOffset cursor = sid_end;
                            for (std::size_t ti = 0; ti < tn_toks.size(); ++ti)
                            {
                                auto r = tree.get(tn_toks[ti]).span.range;
                                if (r.begin < cursor)
                                {
                                    continue;
                                }
                                auto tok = tree.get(tn_toks[ti]).token;
                                if (tok == Token::ScopeResolution
                                    || tok == Token::KwTemplate)
                                {
                                    continue;
                                }
                                if (tok != Token::Identifier)
                                {
                                    continue;
                                }
                                std::string mname =
                                    tree.identifier(tn_toks[ti]);
                                auto msym = lookup_member_sym(
                                    types_.unqualify(cur_ty),
                                    mname
                                );
                                NodeId seg_sid{};
                                if (ti + 1 < tn_toks.size()
                                    && tree.get(tn_toks[ti + 1]).token
                                           == Token::Less)
                                {
                                    for (auto c : tn_sids)
                                    {
                                        auto cr = tree.get(c).span.range;
                                        if (cr.begin == r.begin
                                            && (!seg_sid
                                                || cr.length > tree.get(seg_sid)
                                                                   .span.range
                                                                   .length))
                                        {
                                            seg_sid = c;
                                        }
                                    }
                                }
                                if (seg_sid)
                                {
                                    auto tmpl_sym =
                                        canonical_type_template(msym);
                                    cur_ty = instantiate_type(
                                        tree,
                                        seg_sid,
                                        scope,
                                        NodeId{},
                                        tmpl_sym
                                    );
                                    cursor = tree.get(seg_sid).span.range.end();
                                }
                                else
                                {
                                    auto& md = scopes_.get(msym);
                                    if (md.kind != NameKind::Type)
                                    {
                                        fail(
                                            Error::Type,
                                            "typename member does not name a "
                                            "type"
                                        );
                                    }
                                    cur_ty = md.type;
                                    cursor = r.end();
                                }
                            }
                            auto range = tree.get(tn).span.range;
                            for (auto tok : tree.tokens(n, 256))
                            {
                                auto r = tree.get(tok).span.range;
                                if (in_attr(r)
                                    || (r.begin >= range.begin
                                        && r.end() <= range.end()))
                                {
                                    continue;
                                }
                                auto s = tree.spelling(tok);
                                if (s == "const")
                                {
                                    out.cv = merge(out.cv, CV::Const);
                                }
                                else if (s == "volatile")
                                {
                                    out.cv = merge(out.cv, CV::Volatile);
                                }
                                else if (s == "constexpr")
                                {
                                    out.constant = true;
                                }
                                else if (s == "inline")
                                {
                                    out.inline_ = true;
                                }
                                else if (s == "static")
                                {
                                    out.static_ = true;
                                }
                                else if (s == "extern")
                                {
                                    out.external = true;
                                }
                                else if (s == "mutable")
                                {
                                }
                                else
                                {
                                    fail(
                                        Error::Unsupported,
                                        "unsupported typename-specifier "
                                        "modifiers"
                                    );
                                }
                            }
                            out.type = types_.qualify(cur_ty, out.cv);
                            return out;
                        }
                    }
                }
            }
        }
        if (!has_inline_type_def)
        {
            if (auto raw_special = tree.collect(
                    n,
                    "simple-template-id",
                    opt_.max_region_nodes
                );
                !raw_special.empty())
            {
                std::vector<NodeId> special;
                for (auto c : raw_special)
                {
                    auto r = tree.get(c).span.range;
                    if (!in_decltype(r) && !in_attr(r))
                    {
                        special.push_back(c);
                    }
                }
                if (!special.empty())
                {
                    // Pick the outermost simple-template-id (largest span) so
                    // nested template types like
                    // std::vector<std::pair<std::string, Value>> work!
                    NodeId outer_sid = special.front();
                    for (auto c : special)
                    {
                        if (tree.get(c).span.range.length
                            > tree.get(outer_sid).span.range.length)
                        {
                            outer_sid = c;
                        }
                    }
                    NodeId qualifier{};
                    auto   cores = tree.collect(
                        n,
                        "named-type-core",
                        opt_.max_region_nodes
                    );
                    NodeId outer_core{};
                    for (auto c : cores)
                    {
                        if (tree.get(c).span.range.begin
                                <= tree.get(outer_sid).span.range.begin
                            && tree.get(c).span.range.end()
                                   >= tree.get(outer_sid).span.range.end())
                        {
                            if (!outer_core
                                || tree.get(c).span.range.length
                                       > tree.get(outer_core).span.range.length)
                            {
                                outer_core = c;
                            }
                        }
                    }
                    if (outer_core)
                    {
                        qualifier =
                            tree.direct(outer_core, "nested-name-specifier");
                        if (qualifier
                            && tree.get(qualifier).span.range.end()
                                   > tree.get(outer_sid).span.range.begin)
                        {
                            fail(
                                Error::Unsupported,
                                "dependent template qualifier"
                            );
                        }
                    }
                    out.type =
                        instantiate_type(tree, outer_sid, scope, qualifier);
                    auto range = tree.get(outer_sid).span.range;
                    if (qualifier)
                    {
                        auto begin = tree.get(qualifier).span.range.begin;
                        range      = {begin, range.end() - begin};
                    }
                    for (auto tok : tree.tokens(n, 256))
                    {
                        auto r = tree.get(tok).span.range;
                        if (in_attr(r)
                            || (r.begin >= range.begin
                                && r.end() <= range.end()))
                        {
                            continue;
                        }
                        auto s = tree.spelling(tok);
                        if (s == "const")
                        {
                            out.cv = merge(out.cv, CV::Const);
                        }
                        else if (s == "volatile")
                        {
                            out.cv = merge(out.cv, CV::Volatile);
                        }
                        else if (s == "constexpr")
                        {
                            out.constant = true;
                        }
                        else if (s == "inline")
                        {
                            out.inline_ = true;
                        }
                        else if (s == "static")
                        {
                            out.static_ = true;
                        }
                        else if (s == "extern")
                        {
                            out.external = true;
                        }
                        else if (s == "consteval")
                        {
                            out.immediate = true;
                        }
                        else if (s == "explicit")
                        {
                        }
                        else if (s == "mutable")
                        {
                            out.mutable_ = true;
                        }
                        else
                        {
                            fail(
                                Error::Unsupported,
                                "unsupported template type modifiers"
                            );
                        }
                    }
                    out.type = types_.qualify(out.type, out.cv);
                    return out;
                }
            }
        }
        NodeId nominal{};
        for (auto kind :
             {"class-specifier",
              "enum-specifier",
              "elaborated-type-specifier",
              "decltype-specifier",
              "typename-specifier",
              "named-type-core"})
        {
            auto found = tree.collect(n, kind, 2);
            if (!found.empty())
            {
                if (found.size() != 1)
                {
                    fail(Error::Unsupported, "multiple type cores");
                }
                nominal = found[0];
                break;
            }
        }
        bool                   uns = false, sgn = false, sh = false;
        unsigned               longs = 0;
        std::optional<Builtin> base;
        std::optional<TypeId>  named;
        if (nominal)
        {
            auto kind = tree.get(nominal).symbol;
            if (kind == "class-specifier")
            {
                named = record_declaration(tree, nominal, scope);
            }
            else if (kind == "enum-specifier")
            {
                named = enum_declaration(tree, nominal, scope);
            }
            else if (kind == "elaborated-type-specifier")
            {
                named = elaborated(tree, nominal, scope, false);
            }
            else if (kind == "decltype-specifier")
            {
                named = decltype_type(tree, nominal, scope);
            }
            else
            {
                auto id = unique_syntax(tree, nominal, scope);
                if (active_packs_.contains(id))
                {
                    fail(Error::Type, "unexpanded type parameter pack");
                }
                auto& decl = scopes_.get(id);
                if (decl.kind != NameKind::Type)
                {
                    fail(Error::Type, "name is not a type");
                }
                named = decl.type;
                publish(
                    nominal,
                    st::Field(st::Facet::Binding),
                    st::Value::node(decl.syntax)
                );
            }
        }
        auto set = [&](Builtin b)
        {
            if (base || named || out.automatic)
            {
                fail(Error::Type, "conflicting type specifiers");
            }
            base = b;
        };
        std::vector<ByteRange> tc_ranges;
        {
            bool has_auto_tok = false;
            for (auto tok : tree.tokens(n, opt_.max_region_nodes))
            {
                if (tree.get(tok).token == Token::KwAuto)
                {
                    has_auto_tok = true;
                    break;
                }
            }
            if (has_auto_tok)
            {
                for (auto tc :
                     tree.collect(n, "type-constraint", opt_.max_region_nodes))
                {
                    tc_ranges.push_back(tree.get(tc).span.range);
                }
            }
        }
        for (auto pt : tree.collect(n, "placeholder-type-specifier", 2))
        {
            auto ptoks = tree.tokens(pt, 16);
            if (ptoks.size() >= 4
                && tree.get(ptoks[ptoks.size() - 4]).token == Token::KwDecltype
                && tree.get(ptoks[ptoks.size() - 3]).token == Token::LeftParen
                && tree.get(ptoks[ptoks.size() - 2]).token == Token::KwAuto
                && tree.get(ptoks.back()).token == Token::RightParen)
            {
                if (base || named || out.automatic)
                {
                    fail(Error::Type, "conflicting decltype(auto) specifier");
                }
                out.automatic     = true;
                out.decltype_auto = true;
                tc_ranges.push_back(tree.get(pt).span.range);
                break;
            }
        }
        auto in_tc = [&](ByteRange r)
        {
            return std::ranges::any_of(
                tc_ranges,
                [&](ByteRange a)
                {
                    return r.begin >= a.begin && r.end() <= a.end();
                }
            );
        };
        for (auto token : tree.tokens(n, opt_.max_region_nodes))
        {
            auto tr = tree.get(token).span.range;
            if (in_attr(tr) || in_tc(tr))
            {
                continue;
            }
            if (nominal)
            {
                auto nr = tree.get(nominal).span.range;
                if (tr.begin >= nr.begin && tr.end() <= nr.end())
                {
                    continue;
                }
            }
            auto s  = tree.spelling(token);
            using B = Builtin;
            if (s == "const")
            {
                if (contains(out.cv, CV::Const))
                {
                    fail(Error::Type, "duplicate const");
                }
                out.cv = merge(out.cv, CV::Const);
            }
            else if (s == "volatile")
            {
                if (contains(out.cv, CV::Volatile))
                {
                    fail(Error::Type, "duplicate volatile");
                }
                out.cv = merge(out.cv, CV::Volatile);
            }
            else if (s == "unsigned")
            {
                if (uns || sgn)
                {
                    fail(Error::Type, "conflicting signedness");
                }
                uns = true;
            }
            else if (s == "signed")
            {
                if (uns || sgn)
                {
                    fail(Error::Type, "conflicting signedness");
                }
                sgn = true;
            }
            else if (s == "short")
            {
                if (sh)
                {
                    fail(Error::Type, "duplicate short");
                }
                sh = true;
            }
            else if (s == "long")
            {
                if (++longs > 2)
                {
                    fail(Error::Type, "too many long specifiers");
                }
            }
            else if (s == "void")
            {
                set(B::Void);
            }
            else if (s == "bool")
            {
                set(B::Bool);
            }
            else if (s == "char")
            {
                set(B::Char);
            }
            else if (s == "char8_t")
            {
                set(B::Char8);
            }
            else if (s == "char16_t")
            {
                set(B::Char16);
            }
            else if (s == "char32_t")
            {
                set(B::Char32);
            }
            else if (s == "wchar_t")
            {
                set(B::WChar);
            }
            else if (s == "int")
            {
                set(B::Int);
            }
            else if (s == "float")
            {
                set(B::Float);
            }
            else if (s == "double")
            {
                set(B::Double);
            }
            else if (s == "auto")
            {
                if (base || named || out.automatic)
                {
                    fail(Error::Type, "conflicting auto type");
                }
                out.automatic = true;
            }
            else if (s == "constexpr")
            {
                if (out.constant)
                {
                    fail(Error::Type, "duplicate constexpr");
                }
                out.constant = true;
            }
            else if (s == "consteval")
            {
                if (out.immediate)
                {
                    fail(Error::Type, "duplicate consteval");
                }
                out.immediate = true;
            }
            else if (s == "constinit")
            {
                if (out.constinit_)
                {
                    fail(Error::Type, "duplicate constinit");
                }
                out.constinit_ = true;
            }
            else if (s == "typedef")
            {
                out.typedef_ = true;
            }
            else if (s == "extern")
            {
                if (out.external)
                {
                    fail(Error::Type, "duplicate extern");
                }
                out.external = true;
            }
            else if (s == "static")
            {
                if (out.static_)
                {
                    fail(Error::Type, "duplicate static");
                }
                out.static_ = true;
            }
            else if (s == "virtual" && member_virtual)
            {
            }
            else if (s == "friend" && member_virtual)
            {
            }
            else if (s == "mutable")
            {
                if (out.mutable_)
                {
                    fail(Error::Type, "duplicate mutable");
                }
                out.mutable_ = true;
            }
            else if (s == "inline")
            {
                out.inline_ = true;
            }
            else if (tree.get(token).token == Token::Identifier)
            {
                if (named || base || out.automatic)
                {
                    fail(
                        Error::Unsupported,
                        "qualified or multiple named types"
                    );
                }
                auto id = single_name(tree, token, scope);
                if (active_packs_.contains(id))
                {
                    fail(Error::Type, "unexpanded type parameter pack");
                }
                auto& decl = scopes_.get(id);
                if (decl.kind != NameKind::Type)
                {
                    fail(Error::Type, "name is not a type");
                }
                named = decl.type;
                publish(
                    token,
                    st::Field(st::Facet::Binding),
                    st::Value::node(decl.syntax)
                );
            }
            else if (s == "thread_local")
            {
                fail_diag(
                    Error::Unsupported,
                    static_cast<std::uint32_t>(
                        diagnostics::ErrorCode::DeclarationInvalidThreadLocal
                    ),
                    "thread_local storage duration",
                    to_diag_span(tree, token)
                );
            }
            else
            {
                fail_diag(
                    Error::Unsupported,
                    static_cast<std::uint32_t>(
                        diagnostics::ErrorCode::InternalNotImplemented
                    ),
                    "declaration specifier '" + std::string(s) + "'",
                    to_diag_span(tree, token)
                );
            }
        }
        if (unsigned(out.constant) + unsigned(out.immediate)
                + unsigned(out.constinit_)
            > 1)
        {
            fail(Error::Type, "conflicting constant specifiers");
        }
        if (out.external && out.static_)
        {
            fail(Error::Type, "conflicting storage specifiers");
        }
        if (named || out.automatic)
        {
            if (uns || sgn || sh || longs)
            {
                fail(Error::Type, "invalid named/placeholder modifiers");
            }
            out.type = named ? types_.qualify(*named, out.cv) : TypeId{};
            return out;
        }
        using B = Builtin;
        if (!base && !uns && !sgn && !sh && !longs)
        {
            fail(Error::Type, "no type specifier");
        }
        auto b = base.value_or(B::Int);
        if (b == B::Int)
        {
            if (sh && longs)
            {
                fail(Error::Type, "conflicting short and long");
            }
            b = sh           ? (uns ? B::UShort : B::Short)
                : longs == 1 ? (uns ? B::ULong : B::Long)
                : longs == 2 ? (uns ? B::ULongLong : B::LongLong)
                : uns        ? B::UInt
                             : B::Int;
        }
        else if (b == B::Char)
        {
            if (sh || longs)
            {
                fail(Error::Type, "invalid char modifiers");
            }
            if (uns)
            {
                b = B::UChar;
            }
            else if (sgn)
            {
                b = B::SChar;
            }
        }
        else if (b == B::Double && longs == 1 && !sh && !uns && !sgn)
        {
            b = B::LongDouble;
        }
        else if (uns || sgn || sh || longs)
        {
            fail(Error::Type, "invalid type modifiers");
        }
        out.type = types_.qualify(types_.builtin(b), out.cv);
        return out;
    }

    std::string Session::literal_operator_name(Tree& tree, NodeId node)
    {
        auto ts = tree.tokens(node, 4);
        if (ts.size() < 2 || tree.get(ts.front()).token != Token::KwOperator)
        {
            fail(Error::Conflict, "literal operator name");
        }
        std::string suffix;
        if (ts.size() == 3 && tree.text(ts[1]) == "\"\""
            && tree.get(ts[2]).token == Token::Identifier)
        {
            suffix = tree.identifier(ts[2]);
        }
        else if (
            ts.size() == 2
            && tree.get(ts[1]).token == Token::UserDefinedStringLiteral
        )
        {
            auto text = tree.text(ts[1]);
            if (!text.starts_with("\"\""))
            {
                fail(Error::Type, "literal operator requires empty string");
            }
            auto raw = std::string_view(text).substr(2);
            auto id  = lexer::rules_detail::scan_identifier(
                raw,
                pg::SyntaxLexerProfile(graph_->profile()),
                true
            );
            if (id.code != diagnostics::ErrorCode::Unknown
                || id.length != raw.size())
            {
                fail(Error::Type, "invalid literal suffix");
            }
            suffix = std::move(id.decoded);
        }
        else
        {
            fail(
                Error::Type,
                "literal operator requires empty string and suffix"
            );
        }
        auto file_id = tree.get(node).span.file;
        bool is_std_mod =
            files_.contains(file_id)
            && (files_.at(file_id).module.name == "std"
                || files_.at(file_id).module.name.starts_with("std."));
        if (suffix.empty())
        {
            fail(Error::Type, "empty literal suffix");
        }
        if (!is_std_mod && (suffix.size() < 2 || suffix.front() != '_'))
        {
            fail(Error::Unsupported, "reserved literal suffix");
        }
        return "operator\"\"" + suffix;
    }

    Session::Decl Session::declarator(
        Tree&   tree,
        NodeId  n,
        TypeId  base,
        ScopeId scope,
        bool    auto_return,
        bool    infer_array_bound,
        bool    allow_defaults
    )
    {
        Depth d(*this);
        if (!n)
        {
            return {{}, base, {}};
        }
        n = tree.unwrap_optional(n);
        if (!n)
        {
            return {{}, base, {}};
        }
        auto& node = tree.get(n);
        auto  k    = tree.kids(n);
        auto  s    = node.symbol;
        // The producer has already excluded operators, attributes, packs
        // and qualification. Keep the actual identifier for diagnostics.
        if (s == "declarator" && k.size() == 1
            && tree.get(k.front()).symbol == "declarator-id")
            return {tree.simple_identifier(k.front()), base, {}};
        if (s == "declarator-id")
        {
            if (method_name_override_)
            {
                auto ts = tree.tokens(n, opt_.max_region_nodes);
                if (!ts.empty() && ts.front() == method_name_override_)
                {
                    return {method_name_override_, base, {}};
                }
            }
            if (destructor_name_)
            {
                auto ts = tree.tokens(n, 3);
                if (ts.size() == 2 && tree.spelling(ts[0]) == "~"
                    && ts[1] == destructor_name_)
                {
                    return {ts[1], base, {}};
                }
            }
            auto qts           = tree.tokens(n, 32);
            bool has_scope_res = std::ranges::any_of(
                qts,
                [&](auto t)
                {
                    return tree.get(t).token == Token::ScopeResolution;
                }
            );
            auto literal = tree.collect(n, "literal-operator-id", 2);
            if (literal.size() == 1
                && (tree.get(literal.front()).span.range == node.span.range
                    || has_scope_res))
            {
                (void)literal_operator_name(tree, literal.front());
                return {
                    literal.front(),
                    base,
                    {},
                    std::nullopt,
                    has_scope_res ? n : NodeId{}
                };
            }
            auto op = tree.collect(n, "operator-function-id", 2);
            if (op.size() == 1
                && (tree.get(op.front()).span.range == node.span.range
                    || has_scope_res))
            {
                auto ts = tree.tokens(op.front(), 8);
                if (ts.size() >= 2
                    && tree.get(ts[0]).token == Token::KwOperator)
                {
                    return {
                        op.front(),
                        base,
                        {},
                        std::nullopt,
                        has_scope_res ? n : NodeId{}
                    };
                }
            }
            if (qts.size() >= 3 && has_scope_res
                && tree.get(qts.back()).token == Token::Identifier)
            {
                return {qts.back(), base, {}, std::nullopt, n};
            }
            return {tree.simple_identifier(n), base, {}};
        }
        if (s == "ptr-operator")
        {
            fail(Error::Conflict, "standalone pointer operator");
        }
        if (s.find("declarator") == std::string_view::npos)
        {
            fail(Error::Unsupported, "unsupported declarator");
        }
        if (k.empty())
        {
            return {{}, base, {}};
        }
        if (s == "noptr-declarator" && k.size() == 2
            && tree.get(k.front()).symbol == "declarator-id")
        {
            auto attr = tree.unwrap_optional(k.back());
            if (attr && tree.get(attr).symbol == "attribute-specifier-seq")
            {
                (void)attributes(tree, attr, AttrPosition::Declaration, scope);
                return declarator(tree, k.front(), base, scope, auto_return,
                                  infer_array_bound, allow_defaults);
            }
        }
        if (tree.get(k[0]).symbol == "ptr-operator")
        {
            auto ts = tree.tokens(k[0], 16);
            if (ts.empty())
            {
                fail(Error::Conflict, "empty pointer operator");
            }
            auto spelling = tree.spelling(ts[0]);
            if (spelling == "*")
            {
                CV cv = CV::None;
                for (std::size_t i = 1; i < ts.size(); ++i)
                {
                    auto x = tree.spelling(ts[i]);
                    if (x == "const")
                    {
                        cv = merge(cv, CV::Const);
                    }
                    else if (x == "volatile")
                    {
                        cv = merge(cv, CV::Volatile);
                    }
                    else
                    {
                        fail(
                            Error::Unsupported,
                            "pointer attribute/member-pointer unsupported"
                        );
                    }
                }
                base = types_.pointer(base, cv);
            }
            else if (spelling == "&" || spelling == "&&")
            {
                if (ts.size() != 1)
                {
                    fail(
                        Error::Unsupported,
                        "reference attributes unsupported"
                    );
                }
                base = types_.ref(base, spelling == "&");
            }
            else
            {
                // Canonical pointer-to-member types in abstract declarators;
                // named member-pointer objects still require lifetime/ABI
                // lowering.
                if (s != "ptr-abstract-declarator")
                {
                    fail(
                        Error::Unsupported,
                        "member pointer needs class semantics"
                    );
                }
                auto star = std::ranges::find_if(
                    ts,
                    [&](auto tok)
                    {
                        return tree.get(tok).token == Token::Star;
                    }
                );
                if (star == ts.end())
                {
                    fail(Error::Conflict, "missing member pointer star");
                }
                auto count = std::size_t(star - ts.begin());
                bool absolute =
                    tree.get(ts.front()).token == Token::ScopeResolution;
                std::vector<std::string> names;
                if (count <= std::size_t(absolute)
                    || (count - std::size_t(absolute)) % 2)
                {
                    fail(
                        Error::Unsupported,
                        "unsupported member pointer owner"
                    );
                }
                for (std::size_t i = absolute ? 1 : 0; i < count; i += 2)
                {
                    if (tree.get(ts[i]).token != Token::Identifier
                        || tree.get(ts[i + 1]).token != Token::ScopeResolution)
                    {
                        fail(
                            Error::Unsupported,
                            "dependent member pointer owner"
                        );
                    }
                    names.push_back(tree.identifier(ts[i]));
                }
                auto found = qualified_lookup(
                    scope,
                    names,
                    tree.get(ts[count - 2]).span.range.begin,
                    absolute
                );
                if (found.status != Status::Valid)
                {
                    if (found.status == Status::Invalid)
                    {
                        fail(Error::Type, "unknown member pointer owner");
                    }
                    require(found.status);
                }
                if (found.symbols.size() != 1)
                {
                    fail(Error::Type, "ambiguous member pointer owner");
                }
                auto& owner = scopes_.get(found.symbols.front());
                if (owner.kind != NameKind::Type
                    || types_.get(owner.type).kind != TypeKind::Record
                    || types_.get(owner.type).cv != CV::None)
                {
                    fail(
                        Error::Type,
                        "member pointer owner must name an unqualified class"
                    );
                }
                CV cv = CV::None;
                for (auto it = star + 1; it != ts.end(); ++it)
                {
                    auto x = tree.spelling(*it);
                    if (x == "const" && !contains(cv, CV::Const))
                    {
                        cv = merge(cv, CV::Const);
                    }
                    else if (x == "volatile" && !contains(cv, CV::Volatile))
                    {
                        cv = merge(cv, CV::Volatile);
                    }
                    else
                    {
                        fail(Error::Unsupported, "member pointer modifier");
                    }
                }
                base =
                    types_.qualify(types_.member_pointer(owner.type, base), cv);
                publish(
                    ts[count - 2],
                    st::Field(st::Facet::Binding),
                    st::Value::node(owner.syntax)
                );
            }
            if (k.size() > 2)
            {
                fail(Error::Unsupported, "pointer declarator shape");
            }
            return declarator(
                tree,
                k.size() == 2 ? k[1] : NodeId{},
                base,
                scope,
                auto_return,
                infer_array_bound,
                allow_defaults
            );
        }
        if (tree.get(k[0]).leaf() && tree.spelling(k[0]) == "(")
        {
            if (k.size() != 3 || tree.spelling(k[2]) != ")")
            {
                fail(Error::Unsupported, "parenthesized declarator shape");
            }
            return declarator(
                tree,
                k[1],
                base,
                scope,
                auto_return,
                infer_array_bound,
                allow_defaults
            );
        }
        if (auto pq = tree.direct(n, "parameters-and-qualifiers"))
        {
            auto ks   = tree.kids(pq);
            auto list = tree.direct(pq, "parameter-declaration-clause");
            std::vector<Param>  params;
            std::vector<TypeId> ts;
            bool                variadic = false, noex = false, msabi = false;
            CV                  fn_cv = CV::None;
            NodeId              noex_node{};
            for (auto tok : ks)
            {
                auto sym = tree.get(tok).symbol;
                auto raw = tree.unwrap_optional(tok);
                if (sym == "Token")
                {
                    continue;
                }
                if (raw
                    && tree.get(raw).symbol == "parameter-declaration-clause")
                {
                    continue;
                }
                if (raw && tree.get(raw).symbol == "noexcept-specifier")
                {
                    noex_node = raw;
                    continue;
                }
                if (raw && tree.get(raw).symbol == "attribute-specifier-seq")
                {
                    msabi = attributes(tree, raw, AttrPosition::Function, scope).msabi;
                    continue;
                }
                if (raw && tree.get(raw).symbol == "cv-qualifier-seq")
                {
                    if (pq != method_qualifiers_)
                    {
                        for (auto t : tree.tokens(raw, 4))
                        {
                            if (tree.spelling(t) != "const"
                                || fn_cv != CV::None)
                            {
                                fail(
                                    Error::Unsupported,
                                    "volatile or duplicate function qualifier"
                                );
                            }
                            fn_cv = CV::Const;
                        }
                    }
                    continue;
                }
                if (pq == method_qualifiers_ && raw
                    && tree.get(raw).symbol == "ref-qualifier")
                {
                    continue;
                }
                fail(
                    Error::Unsupported,
                    "cv/ref/attribute/noexcept expression on function "
                    "declarator"
                );
            }
            std::optional<Param> expanded_pack;
            if (list)
            {
                auto           tokens   = tree.tokens(list, 4096);
                std::ptrdiff_t ellipses = 0, decl_ellipses = 0;
                {
                    int ad = 0;
                    for (auto t : tokens)
                    {
                        auto tk = tree.get(t).token;
                        if (tk == Token::Less)
                        {
                            ++ad;
                        }
                        else if (tk == Token::Greater && ad)
                        {
                            --ad;
                        }
                        else if (tk == Token::ShiftRight)
                        {
                            ad = ad >= 2 ? ad - 2 : 0;
                        }
                        else if (ad == 0 && tk == Token::Ellipsis)
                        {
                            ++ellipses;
                        }
                    }
                }
                auto declarations =
                    tree.collect(list, "parameter-declaration", 4096);
                bool pack_seen = false;
                for (auto p : declarations)
                {
                    // Check for active parameter pack expansion at top level
                    // (outside `<...>`, so `index_sequence<Is...>` is NOT
                    // treated as a parameter pack!)
                    auto ptoks     = tree.tokens(p, 64);
                    bool p_has_ell = false;
                    {
                        int ad = 0;
                        for (auto t : ptoks)
                        {
                            auto tk = tree.get(t).token;
                            if (tk == Token::Less)
                            {
                                ++ad;
                            }
                            else if (tk == Token::Greater && ad)
                            {
                                --ad;
                            }
                            else if (tk == Token::ShiftRight)
                            {
                                ad = ad >= 2 ? ad - 2 : 0;
                            }
                            else if (ad == 0 && tk == Token::Ellipsis)
                            {
                                p_has_ell = true;
                                ++decl_ellipses;
                            }
                        }
                    }
                    if (p_has_ell)
                    {
                        SymbolId pack_sym{};
                        bool   p_const = false, p_lref = false, p_rref = false,
                               p_ptr = false, after_ell = false;
                        NodeId pack_name_tok{};
                        for (auto t : ptoks)
                        {
                            auto tk   = tree.get(t).token;
                            auto sp_s = tree.spelling(t);
                            if (tk == Token::Ellipsis)
                            {
                                after_ell = true;
                                continue;
                            }
                            if (after_ell)
                            {
                                if (tk == Token::Identifier)
                                {
                                    pack_name_tok = t;
                                }
                                continue;
                            }
                            if (tk == Token::KwConst)
                            {
                                p_const = true;
                            }
                            else if (sp_s == "&&")
                            {
                                p_rref = true;
                            }
                            else if (sp_s == "&")
                            {
                                p_lref = true;
                            }
                            else if (sp_s == "*")
                            {
                                p_ptr = true;
                            }
                            else if (tk == Token::Identifier && !pack_sym)
                            {
                                auto f = lookup(
                                    scope,
                                    tree.identifier(t),
                                    tree.get(t).span.range.begin
                                );
                                if (f.status == Status::Valid
                                    && f.symbols.size() == 1
                                    && active_packs_.contains(
                                        f.symbols.front()
                                    ))
                                {
                                    pack_sym = f.symbols.front();
                                }
                            }
                        }
                        if (pack_sym)
                        {
                            if (pack_seen)
                            {
                                fail(
                                    Error::Unsupported,
                                    "multiple parameter packs in declarator"
                                );
                            }
                            pack_seen     = true;
                            auto& pargs   = active_packs_.at(pack_sym);
                            expanded_pack = Param{
                                p,
                                pack_name_tok,
                                types_.nominal(TypeKind::Dependent, p),
                                true
                            };
                            for (auto& pa : pargs)
                            {
                                if (pa.kind != templates::ArgKind::Type)
                                {
                                    fail(
                                        Error::Type,
                                        "non-type argument in type parameter "
                                        "pack"
                                    );
                                }
                                TypeId et = pa.type;
                                if (p_const && !types_.reference(et))
                                {
                                    et = types_.qualify(et, CV::Const);
                                }
                                if (p_ptr)
                                {
                                    et = types_.pointer(et);
                                }
                                if (p_lref)
                                {
                                    auto base_t = types_.remove_reference(et);
                                    if (p_const)
                                    {
                                        base_t =
                                            types_.qualify(base_t, CV::Const);
                                    }
                                    et = types_.ref(base_t, true);
                                }
                                else if (p_rref)
                                {
                                    if (types_.get(et).kind
                                        == TypeKind::LReference)
                                    {
                                        auto base_t =
                                            types_.remove_reference(et);
                                        if (p_const)
                                        {
                                            base_t = types_.qualify(
                                                base_t,
                                                CV::Const
                                            );
                                        }
                                        et = types_.ref(base_t, true);
                                    }
                                    else
                                    {
                                        auto base_t =
                                            types_.remove_reference(et);
                                        if (p_const)
                                        {
                                            base_t = types_.qualify(
                                                base_t,
                                                CV::Const
                                            );
                                        }
                                        et = types_.ref(base_t, false);
                                    }
                                }
                                params.push_back(
                                    {p, NodeId{}, et, false, NodeId{}, false}
                                );
                                ts.push_back(et);
                            }
                            continue;
                        }
                    }
                    auto sp   = tree.direct(p, "decl-specifier-seq");
                    auto spec = specifiers(tree, sp, scope);
                    if (spec.automatic
                        && active_abbreviated_index_
                               < active_abbreviated_types_.size())
                    {
                        spec.type = types_.qualify(
                            active_abbreviated_types_
                                [active_abbreviated_index_++],
                            spec.cv
                        );
                        spec.automatic = false;
                    }
                    if (spec.automatic || spec.constant || spec.immediate
                        || spec.constinit_ || spec.external || spec.static_
                        || spec.typedef_)
                    {
                        fail(
                            Error::Unsupported,
                            "unsupported parameter specifier"
                        );
                    }
                    auto dec = tree.direct(p, "declarator");
                    if (!dec)
                    {
                        dec = tree.direct(p, "abstract-declarator");
                    }
                    auto ds =
                        dec ? tree.tokens(dec, 4096) : std::vector<NodeId>{};
                    bool unnamed_pack =
                        ds.size() == 1
                        && tree.get(ds[0]).token == Token::Ellipsis
                        && (bool(tree.direct(dec, "abstract-pack-declarator"))
                            || !tree.collect(dec, "abstract-pack-declarator", 4)
                                    .empty());
                    bool packed =
                        unnamed_pack
                        || (ds.size() == 2
                            && tree.get(ds[0]).token == Token::Ellipsis
                            && tree.get(ds[1]).token == Token::Identifier);
                    Decl pd;
                    if (packed)
                    {
                        auto& ty = types_.get(spec.type);
                        if (!allowed_parameter_packs_
                            || ty.kind != TypeKind::Dependent
                            || ty.cv != CV::None
                            || !allowed_parameter_packs_->contains(ty.entity)
                            || p != declarations.back() || pack_seen)
                        {
                            fail(
                                Error::Unsupported,
                                "only a trailing bare type function parameter "
                                "pack is lowered"
                            );
                        }
                        pd = {unnamed_pack ? NodeId{} : ds[1], spec.type, {}};
                        pack_seen = true;
                    }
                    else
                    {
                        pd = declarator(tree, dec, spec.type, scope);
                    }
                    auto def = tree.direct(p, "initializer-clause");
                    if (def && (!allow_defaults || packed))
                    {
                        fail(
                            Error::Unsupported,
                            "default arguments only for ordinary free functions"
                        );
                    }
                    bool is_this = false;
                    for (auto tok : tree.kids(p))
                    {
                        auto q = tree.unwrap_optional(tok);
                        if (q == sp || q == dec || q == def)
                        {
                            continue;
                        }
                        if (def && q && tree.get(q).symbol == "Token"
                            && tree.spelling(q) == "=")
                        {
                            continue;
                        }
                        if (q && tree.get(q).leaf()
                            && tree.get(q).token == Token::KwThis
                            && p == declarations.front()
                            && pq == method_qualifiers_)
                        {
                            is_this = true;
                            continue;
                        }
                        if (q)
                        {
                            fail(Error::Unsupported, "parameter modifier");
                        }
                    }
                    params.push_back(
                        {p, pd.name_token, pd.type, packed, def, is_this}
                    );
                    ts.push_back(pd.type);
                }
                if (ellipses > decl_ellipses)
                {
                    if (ellipses - decl_ellipses != 1)
                    {
                        fail(
                            Error::Unsupported,
                            "variadic or complex parameter pack source lowering"
                        );
                    }
                    variadic = true;
                }
                if (decl_ellipses != (pack_seen ? 1 : 0))
                {
                    fail(
                        Error::Unsupported,
                        "variadic or complex parameter pack source lowering"
                    );
                }
            }
            if (params.size() == 1 && types_.is_void(params[0].type)
                && !params[0].name_token)
            {
                params.clear();
                ts.clear();
            }
            if (noex_node)
            {
                auto condition = tree.direct(noex_node, "constant-expression");
                if (condition)
                {
                    if (std::ranges::any_of(
                            params,
                            [&](Param const& pr)
                            {
                                return dependent(types_, pr.type);
                            }
                        ))
                    {
                        fail(
                            Error::Unsupported,
                            "dependent noexcept-specifier"
                        );
                    }
                    auto nscope =
                        scopes_.create(tree.get(noex_node).span.file, scope);

                    struct CloseNScope
                    {
                        Scopes& s;
                        ScopeId id;

                        ~CloseNScope()
                        {
                            s.close(id);
                        }
                    } close_ns{scopes_, nscope};

                    for (std::size_t pi = 0; pi < params.size(); ++pi)
                    {
                        if (!params[pi].name_token || params[pi].pack)
                        {
                            continue;
                        }
                        auto tok = tree.get(params[pi].name_token);
                        (void)scopes_.declare(
                            nscope,
                            {tree.identifier(params[pi].name_token),
                             NameKind::Variable,
                             params[pi].type,
                             params[pi].syntax,
                             tok.span.file,
                             tok.span.range.end()}
                        );
                    }
                    noex = constant_expression(tree, condition, nscope, true)
                               .truth();
                }
                else
                {
                    noex = true;
                }
            }
            bool trailing_decltype_auto = false;
            if (auto trailing = tree.direct(n, "trailing-return-type"))
            {
                if (!auto_return || types_.get(base).kind != TypeKind::Dependent
                    || types_.get(base).cv != CV::None)
                {
                    fail(
                        Error::Type,
                        "trailing return type requires plain auto"
                    );
                }
                auto r = tree.direct(trailing, "nofun-type-id");
                if (!r)
                {
                    fail(Error::Unsupported, "trailing return type");
                }
                auto rk = tree.kids(r);
                if (rk.size() == 1)
                {
                    auto tsp = specifiers(tree, rk[0], scope);
                    if (tsp.decltype_auto)
                    {
                        if (tsp.cv != CV::None)
                        {
                            fail(
                                Error::Unsupported,
                                "cv-qualified decltype(auto)"
                            );
                        }
                        trailing_decltype_auto = true;
                        base = types_.nominal(TypeKind::Dependent, r);
                    }
                    else
                    {
                        base = type_id(tree, r, scope);
                    }
                }
                else
                {
                    base = type_id(tree, r, scope);
                }
            }
            auto f =
                types_.function(base, std::move(ts), variadic, noex, fn_cv, msabi);
            NodeId inner{};
            for (auto c : k)
            {
                auto q = tree.unwrap_optional(c);
                if (q
                    && tree.get(q).symbol.find("declarator")
                           != std::string_view::npos)
                {
                    inner = q;
                    break;
                }
            }
            auto dec = declarator(
                tree,
                inner,
                f,
                scope,
                auto_return,
                infer_array_bound,
                allow_defaults
            );
            if (types_.get(dec.type).kind == TypeKind::Function)
            {
                dec.parameters = std::move(params);
                if (expanded_pack)
                {
                    dec.expanded_pack = expanded_pack;
                }
                dec.decltype_auto |= trailing_decltype_auto;
            }
            else if (
                std::ranges::any_of(
                    params,
                    [](Param const& p)
                    {
                        return bool(p.default_expr);
                    }
                )
            )
            {
                fail(
                    Error::Type,
                    "default argument in non-function declarator"
                );
            }
            return dec;
        }
        auto lb = std::ranges::find_if(
            k,
            [&](auto x)
            {
                return tree.get(x).leaf()
                       && tree.get(x).token == Token::LeftBracket;
            }
        );
        if (lb != k.end())
        {
            auto          bound  = tree.direct(n, "constant-expression");
            std::uint64_t extent = 0;
            if (bound)
            {
                auto v = constant_expression(tree, bound, scope);
                if (v.negative() || !v.bits)
                {
                    fail(Error::Type, "array bound must be positive");
                }
                extent = v.bits;
            }
            else if (!infer_array_bound)
            {
                fail(Error::Unsupported, "unknown array bound");
            }
            auto   a     = types_.array(base, extent);
            NodeId inner = lb == k.begin() ? NodeId{} : k.front();
            return declarator(tree, inner, a, scope, false, infer_array_bound);
        }
        if (k.size() == 1)
        {
            return declarator(
                tree,
                k[0],
                base,
                scope,
                auto_return,
                infer_array_bound,
                allow_defaults
            );
        }
        fail(Error::Unsupported, "unsupported declarator alternative");
    }

    std::uint32_t Session::value_reg(Builder& b, EvalExpr const& x)
    {
        if (x.meta_pointee)
            fail(Error::NonConstant, "reflection pointer cannot escape constant evaluation");
        if (types_.get(x.expr.type).kind == TypeKind::MetaInfo)
        {
            if (x.address != vm::invalid)
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::Load, .dst = r, .a = x.address});
                return r;
            }
            if (x.reg != vm::invalid)
            {
                return x.reg;
            }
            return meta_reg(b, x);
        }
        if (types_.get(x.expr.type).kind == TypeKind::Record
            && x.object != vm::invalid)
        {
            fail(
                Error::Unsupported,
                "record value requires object copy semantics"
            );
        }
        std::uint32_t const vflag =
            contains(types_.get(x.expr.type).cv, CV::Volatile) ? 1u : 0u;
        if (x.union_owner != vm::invalid)
        {
            if (types_.get(x.expr.type).kind == TypeKind::Array)
            {
                auto ptr = b.reg();
                b.emit(
                    {.op  = vm::Op::Project,
                     .dst = ptr,
                     .a   = x.union_owner,
                     .aux = x.union_slot}
                );
                return ptr;
            }
            if (!types_.arithmetic(x.expr.type)
                && types_.get(x.expr.type).kind != TypeKind::Pointer
                && types_.get(x.expr.type).kind != TypeKind::Enum
                && types_.get(x.expr.type).builtin != Builtin::Nullptr)
            {
                fail(Error::Unsupported, "unsupported union member load");
            }
            if (vflag && b.immediate_context)
            {
                return b.trap();
            }
            auto ptr = b.reg();
            b.emit(
                {.op  = vm::Op::Project,
                 .dst = ptr,
                 .a   = x.union_owner,
                 .aux = x.union_slot}
            );
            auto r       = b.reg();
            auto integer = types_.representation(x.expr.type);
            b.emit(
                {.op     = vm::Op::Load,
                 .dst    = r,
                 .a      = ptr,
                 .aux    = vflag,
                 .format = integer ? integer->format : IntFormat{}}
            );
            return r;
        }
        if (types_.get(x.expr.type).kind == TypeKind::Array)
        {
            return x.address != vm::invalid ? x.address : x.reg;
        }
        if (x.address == vm::invalid)
        {
            return x.reg;
        }
        if (!types_.arithmetic(x.expr.type)
            && types_.get(x.expr.type).kind != TypeKind::Pointer
            && types_.get(x.expr.type).kind != TypeKind::Enum
            && types_.get(x.expr.type).builtin != Builtin::Nullptr)
        {
            fail(Error::Unsupported, "unsupported virtual object load");
        }
        if (vflag && b.immediate_context)
        {
            return b.trap();
        }
        auto r       = b.reg();
        auto integer = types_.representation(x.expr.type);
        b.emit(
            {.op     = vm::Op::Load,
             .dst    = r,
             .a      = x.address,
             .aux    = vflag,
             .format = integer ? integer->format : IntFormat{}}
        );
        return r;
    }

    void Session::store_lvalue(Builder& b, EvalExpr const& x, std::uint32_t r)
    {
        if (x.expr.category != Category::LValue
            || contains(types_.get(x.expr.type).cv, CV::Const))
        {
            fail(Error::NotModifiable, "non-modifiable lvalue");
        }
        std::uint32_t const vflag =
            contains(types_.get(x.expr.type).cv, CV::Volatile) ? 1u : 0u;
        if (vflag && b.immediate_context)
        {
            fail(Error::Unsupported, "volatile write in constant expression");
        }
        if (x.union_owner != vm::invalid)
        {
            if (!types_.arithmetic(x.expr.type)
                && types_.get(x.expr.type).kind != TypeKind::Pointer
                && types_.get(x.expr.type).kind != TypeKind::Enum
                && types_.get(x.expr.type).builtin != Builtin::Nullptr)
            {
                fail(Error::Unsupported, "unsupported union member store");
            }
            auto ptr = b.reg();
            b.emit(
                {.op  = vm::Op::ActivateUnionMember,
                 .dst = ptr,
                 .a   = x.union_owner,
                 .aux = x.union_slot}
            );
            b.emit({.op = vm::Op::Store, .a = ptr, .b = r, .aux = vflag});
            return;
        }
        if (x.address != vm::invalid)
        {
            if (!types_.arithmetic(x.expr.type)
                && types_.get(x.expr.type).kind != TypeKind::Pointer
                && types_.get(x.expr.type).kind != TypeKind::Enum
                && types_.get(x.expr.type).builtin != Builtin::Nullptr
                && types_.get(x.expr.type).kind != TypeKind::MetaInfo)
            {
                fail(Error::Unsupported, "unsupported virtual object store");
            }
            b.emit({.op = vm::Op::Store, .a = x.address, .b = r, .aux = vflag});
        }
        else if (x.symbol && b.locals.contains(x.symbol))
        {
            b.move(x.reg, r);
        }
        else
        {
            fail(Error::Unsupported, "assignment to non-local storage");
        }
    }

    Session::EvalExpr Session::floating_literal(
        std::string_view spelling,
        Builder&         b
    )
    {
        std::string text;
        for (char c : spelling)
        {
            if (c != '\'')
            {
                text += c;
            }
        }
        if (text.empty())
        {
            fail(Error::Type, "empty floating literal");
        }
        auto kind = Builtin::Double;
        if (text.back() == 'f' || text.back() == 'F')
        {
            kind = Builtin::Float;
            text.pop_back();
        }
        else if (text.back() == 'l' || text.back() == 'L')
        {
            kind = Builtin::LongDouble;
            text.pop_back();
        }
        auto             type   = types_.builtin(kind);
        auto             width  = float_width(type);
        std::string_view v      = text;
        auto             format = std::chars_format::general;
        if (v.starts_with("0x") || v.starts_with("0X"))
        {
            v.remove_prefix(2);
            format = std::chars_format::hex;
        }
        auto parse = [&]<class T, class U>() -> Floating
        {
            if constexpr (
                sizeof(T) == sizeof(U) && std::numeric_limits<T>::is_iec559
                && std::numeric_limits<T>::radix == 2
            )
            {
                T    x{};
                auto result =
                    std::from_chars(v.data(), v.data() + v.size(), x, format);
                if (result.ec == std::errc::result_out_of_range)
                {
                    fail(
                        Error::Unsupported,
                        "floating literal outside host parser range"
                    );
                }
                if (result.ec != std::errc{}
                    || result.ptr != v.data() + v.size())
                {
                    fail(
                        Error::Unsupported,
                        "unsupported floating literal syntax or suffix"
                    );
                }
                Floating f{std::uint8_t(width), std::bit_cast<U>(x)};
                if (!f.valid())
                {
                    fail(Error::Overflow, "nonfinite floating literal");
                }
                return f;
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "host literal parser lacks IEEE target format"
                );
            }
        };
        return {
            {type},
            b.floating(
                width == 32 ? parse.template operator()<float, std::uint32_t>()
                            : parse.template operator()<double, std::uint64_t>()
            )
        };
    }

    Session::CtorSelection Session::implicit_constructor(
        Expr   x,
        TypeId destination
    )
    {
        auto type  = types_.unqualify(types_.remove_reference(destination));
        auto src_u = types_.unqualify(types_.remove_reference(x.type));
        if (!types_.record(type) || src_u == type)
        {
            return {};
        }
        auto it = record_operations_.find(types_.get(type).entity);
        if (it == record_operations_.end())
        {
            return {};
        }
        std::vector<Candidate> candidates;
        auto&                  cs = it->second.constructors;
        for (std::size_t i = 0; i < cs.size(); ++i)
        {
            auto& c   = cs[i];
            auto& sig = types_.get(c.signature);
            if (c.copy || c.move || c.explicit_ || sig.parameters.empty())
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
            if (sig.parameters.size() - dcnt <= 1)
            {
                candidates.push_back(
                    {.id          = i + 1,
                     .parameters  = sig.parameters,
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
            std::span<Expr const>(&x, 1),
            [&](Expr e, TypeId dst)
            {
                auto r = convert(types_, e, dst);
                if (r.status == Status::Unsupported)
                {
                    r.status = Status::Invalid;
                }
                return r;
            }
        );
        if (selected.status != Status::Valid)
        {
            return {selected.status, nullptr, selected.error};
        }
        return {Status::Valid, &cs.at(selected.candidate - 1), Error::None};
    }

    Session::ConversionFunction Session::select_conversion_function(
        Expr   x,
        TypeId to,
        bool   explicit_ok
    )
    {
        auto  src    = types_.unqualify(types_.remove_reference(x.type));
        auto* record = types_.record(src);
        if (!record)
        {
            return {};
        }
        {
            Expr to_expr{types_.remove_reference(to), Category::PRValue};
            auto try_inst_conv = [&](TypeId owner_t)
            {
                auto ent = types_.get(types_.unqualify(owner_t)).entity;
                auto sit = nominal_scopes_.find(ent);
                if (sit == nominal_scopes_.end())
                {
                    return;
                }
                std::vector<SymbolId> conv_tmpls;
                for (auto const& [tsym, _] : ast_function_templates_)
                {
                    auto const& td = scopes_.get(tsym);
                    if (td.declaring_scope == sit->second
                        && td.name.starts_with("$conv_"))
                    {
                        conv_tmpls.push_back(tsym);
                    }
                }
                for (auto tsym : conv_tmpls)
                {
                    try
                    {
                        (void)instantiate_member_template(
                            owner_t,
                            tsym,
                            std::span<Expr const>(&to_expr, 1),
                            {}
                        );
                    }
                    catch (...)
                    {}
                }
            };
            try_inst_conv(src);
            try
            {
                walk_bases(
                    src,
                    [&](TypeId bt, std::span<std::uint32_t const>)
                    {
                        try_inst_conv(bt);
                    }
                );
            }
            catch (...)
            {}
        }
        auto it = record_methods_.find(types_.get(src).entity);
        if (it == record_methods_.end())
        {
            return {};
        }
        if (types_.reference(to))
        {
            auto& ref = types_.get(to);
            auto  cv  = types_.get(ref.element).cv;
            if (contains(cv, CV::Volatile))
            {
                return {};
            }
        }

        struct Viable
        {
            Method const* m;
            Conversion    before, after;
            TypeId        object;
        };

        std::vector<Viable> v;
        for (auto& m : it->second)
        {
            if (!m.conversion || (m.explicit_ && !explicit_ok))
            {
                continue;
            }
            auto result = types_.get(m.declaration.type).element;
            if (m.explicit_
                && types_.unqualify(types_.remove_reference(to))
                       != types_.unqualify(types_.remove_reference(result)))
            {
                continue;
            }
            if (m.ref == 'r' && x.category == Category::LValue)
            {
                continue;
            }
            auto obj     = method_object_parameter(m, src, x.category);
            auto before  = convert(types_, x, obj);
            auto res_cat = types_.get(result).kind == TypeKind::LReference
                               ? Category::LValue
                           : types_.get(result).kind == TypeKind::RReference
                               ? Category::XValue
                               : Category::PRValue;
            auto after =
                convert(types_, {types_.remove_reference(result), res_cat}, to);
            if (before.status == Status::Valid && after.status == Status::Valid)
            {
                v.push_back({&m, before, after, obj});
            }
        }
        if (v.empty())
        {
            return {};
        }
        auto better = [&](Viable const& a, Viable const& b)
        {
            if (a.object != b.object)
            {
                auto& ap = types_.get(a.object);
                auto& bp = types_.get(b.object);
                if (ap.kind != bp.kind && x.category != Category::LValue)
                {
                    return ap.kind == TypeKind::RReference;
                }
                auto ac = types_.get(ap.element).cv,
                     bc = types_.get(bp.element).cv;
                if (ac != bc)
                {
                    return contains(bc, ac);
                }
            }
            return a.after.rank < b.after.rank;
        };
        std::size_t best = 0;
        for (std::size_t i = 1; i < v.size(); ++i)
        {
            if (better(v[i], v[best]))
            {
                best = i;
            }
        }
        for (std::size_t i = 0; i < v.size(); ++i)
        {
            if (i != best && !better(v[best], v[i]))
            {
                return {Status::Unsupported, nullptr, {}, Error::Ambiguous};
            }
        }
        return {Status::Valid, v[best].m, v[best].after, Error::None};
    }

    Conversion Session::conversion_sequence(Expr x, TypeId to)
    {
        if (x.overload_set != 0)
        {
            auto sym = resolve_overload_address(x.overload_set, to);
            if (!sym)
            {
                return {Status::Invalid};
            }
            return {Status::Valid, ConversionRank::Exact};
        }
        auto standard = convert(types_, x, to);
        if (standard.status == Status::Valid
            || standard.status == Status::Pending
            || standard.status == Status::Limit
            || standard.status == Status::Conflict)
        {
            return standard;
        }
        auto base = types_.remove_reference(to);
        if (types_.record(types_.remove_reference(x.type)))
        {
            if (types_.get(to).kind == TypeKind::Pointer
                && types_.get(types_.get(to).element).kind
                       == TypeKind::Function)
            {
                auto ent =
                    types_
                        .get(types_.unqualify(types_.remove_reference(x.type)))
                        .entity;
                auto target_fn = types_.get(to).element;
                if (auto tit = captureless_lambda_thunks_.find(ent);
                    tit != captureless_lambda_thunks_.end())
                {
                    auto& a = types_.get(tit->second.first);
                    auto& c = types_.get(target_fn);
                    if (tit->second.first == target_fn
                        || (a.kind == TypeKind::Function
                            && c.kind == TypeKind::Function && a.noexcept_
                            && !c.noexcept_ && a.element == c.element
                            && a.parameters == c.parameters
                            && a.msabi == c.msabi && a.variadic == c.variadic))
                    {
                        return {Status::Valid, ConversionRank::UserDefined};
                    }
                }
            }
            auto c = select_conversion_function(x, to);
            if (c.status == Status::Valid)
            {
                return {
                    Status::Valid,
                    ConversionRank::UserDefined,
                    0,
                    std::uint64_t(c.method->function) + 1,
                    c.standard.rank
                };
            }
            if (!types_.record(base))
            {
                return {Status::Invalid};
            }
        }
        if (!types_.record(base))
        {
            return standard;
        }
        if (types_.reference(to))
        {
            auto& r  = types_.get(to);
            auto  cv = types_.get(base).cv;
            if (contains(cv, CV::Volatile)
                || (r.kind == TypeKind::LReference && !contains(cv, CV::Const)))
            {
                return {};
            }
        }
        auto selected = implicit_constructor(x, to);
        if (selected.status != Status::Valid)
        {
            return {selected.status};
        }
        return {Status::Valid, ConversionRank::UserDefined};
    }

    std::uint32_t Session::adjust_base(
        Builder&      b,
        std::uint32_t address,
        TypeId        derived,
        TypeId        base,
        bool          nullable
    )
    {
        auto path = base_path(types_, derived, base);
        require(path.status, Error::Conversion);
        if (!path.accessible)
        {
            fail(Error::Conversion, "inaccessible base conversion");
        }
        if (path.slots.empty())
        {
            return address;
        }
        auto          result = b.reg();
        std::uint32_t branch = vm::invalid;
        if (nullable)
        {
            b.move(result, address);
            branch           = b.emit({.op = vm::Op::Branch, .a = address});
            b.code[branch].b = b.pc();
        }
        auto current = address;
        for (auto slot : path.slots)
        {
            auto next = b.reg();
            b.emit(
                {.op = vm::Op::Project, .dst = next, .a = current, .aux = slot}
            );
            current = next;
        }
        b.move(result, current);
        if (nullable)
        {
            b.code[branch].aux = b.pc();
        }
        return result;
    }

    std::uint32_t Session::record_source(
        Builder&        b,
        EvalExpr const& x,
        TypeId          to
    )
    {
        auto obj_id = x.object;
        if (obj_id == vm::invalid && x.address != vm::invalid)
        {
            (void)ensure_complete_record(x.expr.type);
            if (types_.record(x.expr.type))
            {
                obj_id = project_object(b, x.expr.type, x.address);
            }
        }
        if (obj_id == vm::invalid || x.address == vm::invalid
            || contains(types_.get(x.expr.type).cv, CV::Volatile))
        {
            fail(
                Error::Unsupported,
                "record copy requires an addressable nonvolatile source"
            );
        }
        if (types_.unqualify(x.expr.type) == types_.unqualify(to))
        {
            return obj_id;
        }
        auto base =
            types_.qualify(types_.unqualify(to), types_.get(x.expr.type).cv);
        auto address = adjust_base(b, x.address, x.expr.type, base, false);
        return project_object(b, base, address);
    }

    std::uint32_t Session::materialize_converting_record(
        Builder&        b,
        EvalExpr const& x,
        TypeId          to
    )
    {
        if (types_.record(types_.remove_reference(x.expr.type)))
        {
            auto cf = select_conversion_function(x.expr, to);
            if (cf.status == Status::Valid)
            {
                auto res = call_conversion_function(b, x, to);
                return record_source(
                    b,
                    res,
                    types_.unqualify(types_.remove_reference(to))
                );
            }
        }
        auto selected = implicit_constructor(x.expr, to);
        require(selected.status, selected.error);
        auto& c = *selected.member;
        if (c.deleted())
        {
            fail(Error::Deleted, "use of deleted converting constructor");
        }
        if (c.access != Access::Public)
        {
            fail(Error::Conversion, "inaccessible converting constructor");
        }
        auto  type   = types_.unqualify(types_.remove_reference(to));
        auto  id     = temporary_object(b, type);
        auto  args   = ctor_addresses(b, id);
        auto& params = types_.get(c.signature).parameters;
        auto  p0     = params.front();
        if (types_.get(p0).kind == TypeKind::Record)
        {
            auto rid = record_source(b, x, p0);
            args.push_back(b.objects.at(rid).address);
        }
        else
        {
            args.push_back(converted(b, x, p0));
        }
        if (params.size() > 1)
        {
            auto dit = ctor_default_exprs_.find(c.function);
            if (dit == ctor_default_exprs_.end())
            {
                fail(
                    Error::Type,
                    "missing converting constructor default argument"
                );
            }
            for (std::size_t idx = 1; idx < params.size(); ++idx)
            {
                auto [dnode, dscope] = dit->second.at(idx);
                Tree dtree(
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
        (void)hidden_call(b, c.function, args);
        arm_destructor(b, id);
        b.temporaries.push_back(id);
        return id;
    }

    std::uint32_t Session::bound_argument(
        Builder&        b,
        EvalExpr const& x,
        TypeId          to
    )
    {
        if (x.expr.overload_set != 0)
        {
            auto sym = resolve_overload_address(x.expr.overload_set, to);
            if (!sym)
            {
                fail(Error::Conversion, "unresolved overloaded function");
            }
            if (immediate_functions_.contains(sym))
            {
                fail(Error::Type, "cannot take address of immediate function");
            }
            if (deleted_functions_.contains(sym))
            {
                fail(Error::Deleted, "cannot take address of deleted function");
            }
            auto faddr = b.func_addr(function_ids_.at(sym));
            auto base  = types_.get(to).element;
            if (types_.get(base).kind == TypeKind::Function)
            {
                return faddr;
            }
            auto id = temporary_object(b, base);
            b.emit(
                {.op = vm::Op::Store, .a = b.objects.at(id).address, .b = faddr}
            );
            b.temporaries.push_back(id);
            return b.objects.at(id).address;
        }
        auto c = conversion_sequence(x.expr, to);
        require(c.status, Error::Conversion);
        auto base = types_.get(to).element;
        if (c.rank == ConversionRank::UserDefined)
        {
            if (types_.record(base))
            {
                return b.objects.at(materialize_converting_record(b, x, to))
                    .address;
            }
            auto value = call_conversion_function(b, x, to);
            auto id    = temporary_object(b, base);
            initialize_leaf(b, id, value);
            b.temporaries.push_back(id);
            return b.objects.at(id).address;
        }
        if (types_.record(base) && types_.record(x.expr.type)
            && types_.unqualify(base) != types_.unqualify(x.expr.type))
        {
            if (x.address == vm::invalid)
            {
                fail(
                    Error::Unsupported,
                    "base reference needs an object address"
                );
            }
            return adjust_base(b, x.address, x.expr.type, base, false);
        }
        bool same = types_.unqualify(base) == types_.unqualify(x.expr.type);
        if (same && x.address != vm::invalid)
        {
            return x.address;
        }
        if (same && types_.record(base) && x.object != vm::invalid
            && b.objects.at(x.object).address != vm::invalid)
        {
            return b.objects.at(x.object).address;
        }
        if (same && types_.get(base).kind == TypeKind::Array
            && x.reg != vm::invalid)
        {
            return x.reg;
        }
        if (same && x.union_owner != vm::invalid)
        {
            auto ptr = b.reg();
            b.emit(
                {.op  = vm::Op::Project,
                 .dst = ptr,
                 .a   = x.union_owner,
                 .aux = x.union_slot}
            );
            return ptr;
        }
        if ((!same || x.expr.category == Category::PRValue
             || (x.address == vm::invalid
                 && contains(types_.get(base).cv, CV::Const)))
            && (types_.arithmetic(base)
                || types_.get(base).kind == TypeKind::Pointer
                || types_.get(base).kind == TypeKind::Enum
                || types_.get(base).builtin == Builtin::Nullptr))
        {
            auto id = temporary_object(b, base);
            initialize_leaf(b, id, x);
            b.temporaries.push_back(id);
            return b.objects.at(id).address;
        }
        fail(
            Error::Unsupported,
            "reference argument needs an existing addressable object"
        );
    }

    std::uint32_t Session::converted(
        Builder&        b,
        EvalExpr const& x,
        TypeId          to,
        bool            explicit_ok
    )
    {
        if (types_.reference(to))
        {
            return bound_argument(b, x, to);
        }
        if (x.expr.overload_set != 0)
        {
            auto sym = resolve_overload_address(x.expr.overload_set, to);
            if (!sym)
            {
                fail(Error::Conversion, "unresolved overloaded function");
            }
            if (immediate_functions_.contains(sym))
            {
                fail(Error::Type, "cannot take address of immediate function");
            }
            if (deleted_functions_.contains(sym))
            {
                fail(Error::Deleted, "cannot take address of deleted function");
            }
            return b.func_addr(function_ids_.at(sym));
        }
        if (types_.get(to).kind == TypeKind::MetaInfo)
        {
            if (contains(types_.get(to).cv, CV::Volatile))
            {
                fail(Error::Unsupported, "volatile reflection conversion");
            }
            return meta_reg(b, x);
        }
        if (types_.record(x.expr.type)
            && (types_.arithmetic(to)
                || types_.get(to).kind == TypeKind::Pointer))
        {
            if (types_.get(to).kind == TypeKind::Pointer
                && types_.get(types_.get(to).element).kind
                       == TypeKind::Function)
            {
                auto ent = types_.get(types_.unqualify(x.expr.type)).entity;
                auto target_fn = types_.get(to).element;
                if (auto tit = captureless_lambda_thunks_.find(ent);
                    tit != captureless_lambda_thunks_.end())
                {
                    auto& a = types_.get(tit->second.first);
                    auto& c = types_.get(target_fn);
                    if (tit->second.first == target_fn
                        || (a.kind == TypeKind::Function
                            && c.kind == TypeKind::Function && a.noexcept_
                            && !c.noexcept_ && a.element == c.element
                            && a.parameters == c.parameters
                            && a.msabi == c.msabi && a.variadic == c.variadic))
                    {
                        auto r = b.reg();
                        b.emit(
                            {.op  = vm::Op::FuncAddr,
                             .dst = r,
                             .aux = tit->second.second}
                        );
                        return r;
                    }
                }
            }
            auto value = call_conversion_function(b, x, to, explicit_ok);
            return converted(b, value, to);
        }
        auto c = convert(types_, x.expr, to);
        require(c.status, Error::Conversion);
        auto from = decay(types_, x.expr.type);
        auto reg  = value_reg(b, x);
        if (auto f = types_.integral(to))
        {
            if (types_.floating(from))
            {
                (void)float_width(from);
            }
            if (!types_.integral(from) && !types_.unscoped_enum(from)
                && !types_.floating(from) && !is_nullptr(types_, from)
                && types_.get(from).kind != TypeKind::Pointer)
            {
                return b.trap(true);
            }
            if (reg == vm::invalid)
            {
                return b.trap(true);
            }
            return b.cast(reg, f->format);
        }
        if (types_.floating(to))
        {
            if ((!types_.arithmetic(from) && !types_.unscoped_enum(from))
                || reg == vm::invalid)
            {
                return b.trap(true);
            }
            if (types_.floating(from))
            {
                (void)float_width(from);
            }
            return b.float_cast(reg, float_width(to));
        }
        if (types_.get(to).kind == TypeKind::Pointer)
        {
            if (x.expr.null_constant)
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::Null, .dst = r});
                return r;
            }
            if (is_nullptr(types_, from))
            {
                return reg;
            }
            if (types_.get(from).kind == TypeKind::Pointer)
            {
                auto p = types_.get(from).element, q = types_.get(to).element;
                if (types_.record(p) && types_.record(q)
                    && types_.unqualify(p) != types_.unqualify(q))
                {
                    return adjust_base(b, reg, p, q, true);
                }
                return reg;
            }
        }
        if (from == types_.unqualify(to) && !types_.floating(to))
        {
            return reg;
        }
        if (types_.get(to).kind == TypeKind::MemberPointer
            && types_.unqualify(x.expr.type) == types_.unqualify(to))
        {
            return reg;
        }
        return b.trap(true);
    }

    bool Session::member_access_context(
        Builder& b,
        TypeId   owner,
        Access   member_access,
        bool     is_base_subobject_op,
        TypeId   object_receiver_type
    )
    {
        auto u_owner      = types_.unqualify(owner);
        auto entity       = types_.get(u_owner).entity;
        auto check_friend = [&](NodeId ctx_ent, TypeId ctx_ty) -> bool
        {
            if (ctx_ent == entity)
            {
                return true;
            }
            auto friends = record_friends_.find(entity);
            if (friends != record_friends_.end()
                && friends->second.contains(ctx_ent))
            {
                return true;
            }
            auto tfs = template_friends_.find(entity);
            if (tfs != template_friends_.end())
            {
                auto sit =
                    record_specialization_info_.find(types_.unqualify(ctx_ty));
                if (sit != record_specialization_info_.end()
                    && tfs->second.contains(
                        canonical_type_template(sit->second.primary)
                    ))
                {
                    return true;
                }
            }
            return false;
        };
        if (active_friend_owner_
            && check_friend(
                types_.get(active_friend_owner_).entity,
                active_friend_owner_
            ))
        {
            return true;
        }
        if (!active_function_ctx_.second.empty())
        {
            if (auto ffit = record_friend_functions_.find(entity);
                ffit != record_friend_functions_.end()
                && ffit->second.contains(active_function_ctx_))
            {
                return true;
            }
        }
        if (b.this_object != vm::invalid)
        {
            auto bty = b.objects.at(b.this_object).type;
            if (check_friend(types_.get(bty).entity, bty))
            {
                return true;
            }
        }
        if (member_access == Access::Protected)
        {
            auto is_same_or_derived = [&](TypeId sub, TypeId base) -> bool
            {
                auto usub  = types_.unqualify(types_.remove_reference(sub));
                auto ubase = types_.unqualify(types_.remove_reference(base));
                if (types_.get(usub).kind != TypeKind::Record
                    || types_.get(ubase).kind != TypeKind::Record)
                {
                    return false;
                }
                if (types_.get(usub).entity == types_.get(ubase).entity)
                {
                    return true;
                }
                std::set<NodeId> visited;
                auto             dfs = [&](auto&& self, TypeId cur) -> bool
                {
                    auto ucur = types_.unqualify(cur);
                    auto cent = types_.get(ucur).entity;
                    if (cent == types_.get(ubase).entity)
                    {
                        return true;
                    }
                    if (!visited.insert(cent).second)
                    {
                        return false;
                    }
                    if (auto* rec = types_.record(ucur))
                    {
                        for (auto const& bs : rec->bases)
                        {
                            if (self(self, bs.type))
                            {
                                return true;
                            }
                        }
                    }
                    return false;
                };
                return dfs(dfs, usub);
            };
            auto check_protected_from = [&](TypeId ctx_ty) -> bool
            {
                if (!ctx_ty || !is_same_or_derived(ctx_ty, u_owner))
                {
                    return false;
                }
                if (is_base_subobject_op)
                {
                    return true;
                }
                if (object_receiver_type)
                {
                    return is_same_or_derived(object_receiver_type, ctx_ty);
                }
                return false;
            };
            if (b.this_object != vm::invalid
                && check_protected_from(b.objects.at(b.this_object).type))
            {
                return true;
            }
            if (active_friend_owner_
                && check_protected_from(active_friend_owner_))
            {
                return true;
            }
        }
        return false;
    }

    Session::MemberLookup Session::find_member(
        TypeId           type,
        std::string_view name
    )
    {
        Depth guard(*this);
        (void)ensure_complete_record(type);
        auto* r = types_.record(type);
        if (!r)
        {
            return {};
        }
        if (!r->virtual_bases.empty())
        {
            return virtual_member_lookup(type, name);
        }
        if (auto it = record_methods_.find(types_.get(type).entity);
            it != record_methods_.end()
            && std::ranges::any_of(
                it->second,
                [&](auto& m)
                {
                    return m.name == name;
                }
            ))
        {
            return {.method = true};
        }
        for (std::size_t i = 0; i < r->members.size(); ++i)
        {
            if (r->members[i].name == name)
            {
                return {
                    &r->members[i],
                    {r->bases.size() + i},
                    r->members[i].access == Access::Public
                };
            }
            if (r->members[i].name.starts_with("__anon_union_"))
            {
                auto sub = find_member(r->members[i].type, name);
                if (sub.member)
                {
                    sub.path.insert(sub.path.begin(), r->bases.size() + i);
                    sub.accessible &= r->members[i].access == Access::Public;
                    return sub;
                }
            }
        }
        MemberLookup found;
        for (std::size_t i = 0; i < r->bases.size(); ++i)
        {
            auto sub = find_member(r->bases[i].type, name);
            if (!sub.member && !sub.method)
            {
                continue;
            }
            if (found.member || found.method)
            {
                fail(Error::Ambiguous, "ambiguous inherited member name");
            }
            sub.path.insert(sub.path.begin(), i);
            sub.accessible &= r->bases[i].access == Access::Public;
            found = std::move(sub);
        }
        return found;
    }

    Session::MemberLookup Session::virtual_member_lookup(
        TypeId           root,
        std::string_view name
    )
    {
        struct Candidate
        {
            TypeId        owner;
            SubobjectPath path;
            MemberLookup  result;
        };

        std::map<SubobjectIdentity, Candidate> visible;
        SubobjectPath                          path;
        std::size_t                            fuel = opt_.max_region_nodes;
        auto visit = [&](auto&& self, TypeId type, bool access) -> void
        {
            if (stop_.stop_requested())
            {
                fail(Error::Cancelled, "virtual member lookup cancelled");
            }
            if (!fuel-- || path.size() >= opt_.depth)
            {
                fail(Error::Budget, "virtual member lookup budget");
            }
            auto* r = types_.record(type);
            if (!r)
            {
                fail(Error::Conflict, "missing member owner");
            }
            MemberLookup own;
            if (auto it = record_methods_.find(types_.get(type).entity);
                it != record_methods_.end()
                && std::ranges::any_of(
                    it->second,
                    [&](auto& m)
                    {
                        return m.name == name;
                    }
                ))
            {
                own.method = true;
            }
            else
            {
                for (std::size_t i = 0; i < r->members.size(); ++i)
                {
                    if (r->members[i].name == name)
                    {
                        own.member = &r->members[i];
                        own.path.push_back(r->bases.size() + i);
                        own.accessible = r->members[i].access == Access::Public;
                        break;
                    }
                }
            }
            if (own.member || own.method)
            {
                own.accessible &= access;
                own.path.insert(own.path.begin(), path.begin(), path.end());
                auto identity = subobject_identity(root, path);
                auto [it, added] =
                    visible.try_emplace(identity, Candidate{type, path, own});
                if (!added && own.accessible && !it->second.result.accessible)
                {
                    it->second = {type, path, own};
                }
                return;
            }
            for (std::size_t i = 0; i < r->bases.size(); ++i)
            {
                auto& edge = r->bases[i];
                path.push_back(std::uint32_t(i));
                self(self, edge.type, access && edge.access == Access::Public);
                path.pop_back();
            }
        };
        visit(visit, types_.unqualify(root), true);
        std::set<SubobjectIdentity> dominated;
        for (auto& [identity, c] : visible)
        {
            if (visible.size() == 1)
            {
                break;
            }
            auto route   = c.path;
            auto descend = [&](auto&& self, TypeId type) -> void
            {
                if (stop_.stop_requested())
                {
                    fail(Error::Cancelled, "member dominance cancelled");
                }
                if (!fuel-- || route.size() >= opt_.depth)
                {
                    fail(Error::Budget, "member dominance budget");
                }
                auto* r = types_.record(type);
                if (!r)
                {
                    fail(Error::Conflict, "missing dominance base");
                }
                for (std::size_t i = 0; i < r->bases.size(); ++i)
                {
                    route.push_back(std::uint32_t(i));
                    auto other = subobject_identity(root, route);
                    if (other != identity && visible.contains(other))
                    {
                        dominated.insert(other);
                    }
                    self(self, r->bases[i].type);
                    route.pop_back();
                }
            };
            descend(descend, c.owner);
        }
        MemberLookup result;
        for (auto& [identity, c] : visible)
        {
            if (!dominated.contains(identity))
            {
                if (result.member || result.method)
                {
                    fail(Error::Ambiguous, "ambiguous inherited member name");
                }
                result = c.result;
            }
        }
        return result;
    }

    std::uint32_t Session::reference_address(EvalExpr const& x, TypeId type)
    {
        if (!supported_lref(type))
        {
            fail(
                Error::Unsupported,
                "reference binding outside scalar lvalue subset"
            );
        }
        auto base = types_.get(type).element;
        if (x.expr.category != Category::LValue)
        {
            if (!contains(types_.get(base).cv, CV::Const)
                || contains(types_.get(base).cv, CV::Volatile))
            {
                fail(
                    Error::Conversion,
                    "non-const lvalue reference cannot bind temporary"
                );
            }
            fail(
                Error::Unsupported,
                "reference temporary materialization not established"
            );
        }
        if (types_.unqualify(x.expr.type) == types_.unqualify(base)
            && !contains(types_.get(base).cv, types_.get(x.expr.type).cv))
        {
            fail(Error::Conversion, "reference binding drops cv qualification");
        }
        auto c = convert(types_, x.expr, type);
        require(c.status, Error::Conversion);
        if (x.address == vm::invalid
            || types_.unqualify(x.expr.type) != types_.unqualify(base))
        {
            fail(
                Error::Unsupported,
                "reference requires an addressable scalar subobject"
            );
        }
        return x.address;
    }

    Session::EvalExpr Session::object_expr(
        Builder&      b,
        std::uint32_t id,
        TypeId        type,
        Category      category
    )
    {
        if (id >= b.objects.size()
            || types_.unqualify(b.objects[id].type) != types_.unqualify(type))
        {
            fail(Error::Conflict, "object projection type mismatch");
        }
        auto& o    = b.objects[id];
        auto  kind = types_.get(type).kind;
        if (types_.reference(type))
        {
            if (!supported_lref(type))
            {
                fail(Error::Unsupported, "unsupported reference projection");
            }
            auto address = b.reg();
            b.emit({.op = vm::Op::Load, .dst = address, .a = o.address});
            auto elem = types_.get(type).element;
            if (types_.record(elem))
            {
                return object_expr(
                    b,
                    project_object(b, elem, address),
                    elem,
                    Category::LValue
                );
            }
            return {{elem, Category::LValue}, vm::invalid, {}, address};
        }
        if (kind == TypeKind::Record)
        {
            return {{type, category}, vm::invalid, {}, o.address, id};
        }
        if (kind == TypeKind::Array)
        {
            return {{type, category}, o.address};
        }
        return {{type, category}, vm::invalid, {}, o.address};
    }

    bool Session::local_member_shadow(
        Builder&         b,
        ScopeId          scope,
        std::string_view name,
        ByteOffset       point
    )
    {
        if (b.this_object == vm::invalid)
        {
            return true;
        }
        auto type = b.objects.at(b.this_object).type;
        auto it   = nominal_scopes_.find(types_.get(type).entity);
        if (it == nominal_scopes_.end())
        {
            return true;
        }
        scopes_.advance_chain(scope, point);
        auto cur = scope;
        for (; cur && cur != it->second; cur = scopes_.parent(cur))
        {
            auto found = scopes_.lookup(cur, name, point, true);
            if (found.status == Status::Valid)
            {
                return true;
            }
            if (found.status != Status::Invalid)
            {
                require(found.status);
            }
        }
        return !cur;
    }

    Session::EvalExpr Session::name_expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto ts_pre = tree.tokens(n, 256);
        if (ts_pre.size() == 1
            && tree.get(ts_pre.front()).token == Token::Identifier)
        {
            auto sp             = tree.identifier(ts_pre.front());
            auto make_int_const = [&](std::uint64_t val)
            {
                auto it = types_.builtin(Builtin::Int);
                return EvalExpr{
                    {it},
                    b.integer(Integer::make(types_.integral(it)->format, val))
                };
            };
            if (sp == "__ORDER_LITTLE_ENDIAN__" || sp == "__BYTE_ORDER__")
            {
                return make_int_const(1234);
            }
            if (sp == "__ORDER_BIG_ENDIAN__")
            {
                return make_int_const(4321);
            }
            if (sp == "__ATOMIC_RELAXED")
            {
                return make_int_const(0);
            }
            if (sp == "__ATOMIC_CONSUME")
            {
                return make_int_const(1);
            }
            if (sp == "__ATOMIC_ACQUIRE")
            {
                return make_int_const(2);
            }
            if (sp == "__ATOMIC_RELEASE")
            {
                return make_int_const(3);
            }
            if (sp == "__ATOMIC_ACQ_REL")
            {
                return make_int_const(4);
            }
            if (sp == "__ATOMIC_SEQ_CST")
            {
                return make_int_const(5);
            }
            if (sp == "__LINE__")
            {
                return make_int_const(1);
            }
            if (sp == "__PRETTY_FUNCTION__" || sp == "__FUNCTION__"
                || sp == "__FILE__")
            {
                std::string sv = (sp == "__FILE__") ? "<source>"
                                 : (sp == "__PRETTY_FUNCTION__"
                                    && !active_pretty_function_.empty())
                                     ? active_pretty_function_
                                     : "<function>";
                auto        elem =
                    types_.qualify(types_.builtin(Builtin::Char), CV::Const);
                auto arr = types_.array(elem, sv.size() + 1);
                return {
                    {arr, Category::LValue},
                    static_string(b, Builtin::Char, sv)
                };
            }
        }
        if (b.this_object != vm::invalid)
        {
            auto ts = ts_pre;
            if (ts.size() == 1
                && tree.get(ts.front()).token == Token::Identifier)
            {
                auto token    = ts.front();
                auto spelling = tree.identifier(token);
                if (!local_member_shadow(
                        b,
                        scope,
                        spelling,
                        tree.get(token).span.range.begin
                    ))
                {
                    auto self   = b.objects.at(b.this_object).type;
                    auto member = find_member(self, spelling);
                    if (member.method)
                    {
                        fail(
                            Error::Unsupported,
                            "member function name requires call context"
                        );
                    }
                    if (member.member)
                    {
                        if (!member.accessible && member.path.size() != 1
                            && !member_access_context(b, self))
                        {
                            fail(
                                Error::Unsupported,
                                "inaccessible inherited member"
                            );
                        }
                        // Unqualified field lookup uses the implicit object.
                        // A mutable field drops only the enclosing const.
                        auto owner_cv = types_.get(self).cv;
                        if (member.member->is_mutable)
                            owner_cv = CV(unsigned(owner_cv) & ~unsigned(CV::Const));
                        auto          id      = b.this_object;
                        std::uint32_t u_owner = vm::invalid, u_slot = 0;
                        bool          u_leaf = false;
                        for (std::size_t pi = 0; pi < member.path.size(); ++pi)
                        {
                            auto  slot  = member.path[pi];
                            auto* cur_r = types_.record(b.objects.at(id).type);
                            if (cur_r && cur_r->is_union)
                            {
                                u_owner = b.objects.at(id).address;
                                u_slot  = std::uint32_t(slot);
                                if (slot < b.objects.at(id).children.size())
                                {
                                    id = b.objects.at(id).children[slot];
                                }
                                else
                                {
                                    auto mt = types_.qualify(
                                        cur_r->members.at(slot).type,
                                        owner_cv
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
                            if (slot >= b.objects.at(id).children.size())
                            {
                                fail(
                                    Error::Conflict,
                                    "implicit member projection"
                                );
                            }
                            id = b.objects.at(id).children[slot];
                        }
                        auto type = types_.qualify(
                            member.member->type,
                            owner_cv
                        );
                        publish(
                            token,
                            st::Field(st::Facet::Binding),
                            st::Value::node(member.member->syntax)
                        );
                        if (u_leaf)
                        {
                            EvalExpr out{
                                {types_.remove_reference(type),
                                 Category::LValue},
                                vm::invalid,
                                {},
                                vm::invalid,
                                vm::invalid,
                                vm::invalid
                            };
                            out.union_owner = u_owner;
                            out.union_slot  = u_slot;
                            return out;
                        }
                        auto out = object_expr(b, id, type);
                        if (u_owner != vm::invalid && !types_.record(type))
                        {
                            out.union_owner = u_owner;
                            out.union_slot  = u_slot;
                        }
                        return out;
                    }
                }
            }
        }
        {
            auto r = lookup_syntax(tree, n, scope);
            if (r.status == Status::Valid && !r.symbols.empty())
            {
                bool has_fn_or_tmpl = std::ranges::any_of(
                    r.symbols,
                    [&](SymbolId s)
                    {
                        auto const& d = scopes_.get(s);
                        return d.kind == NameKind::Function
                               || (d.kind == NameKind::Template
                                   && d.function_template);
                    }
                );
                if (has_fn_or_tmpl
                    && (r.symbols.size() > 1
                        || scopes_.get(r.symbols.front()).kind
                               == NameKind::Template))
                {
                    overload_sets_.push_back({r.symbols, {}, false});
                    auto ov_id = std::uint32_t(overload_sets_.size());
                    return {
                        {types_.builtin(Builtin::Void),
                         Category::LValue,
                         false,
                         ov_id}
                    };
                }
            }
        }
        return symbol_expression(unique_syntax(tree, n, scope), b);
    }

    Session::EvalExpr Session::global_subobject_expr(
        Builder&               b,
        GlobalSubobject const& gs,
        SymbolId               sym
    )
    {
        if (gs.is_record)
        {
            auto rec_t = globals_.at(gs.gid).type;
            auto root  = project_object(b, rec_t, b.global_addr(gs.gid));
            auto cid   = b.objects.at(root).children.at(gs.index);
            auto gx    = object_expr(b, cid, gs.type, Category::LValue);
            gx.symbol  = sym;
            return gx;
        }
        auto fmt  = types_.representation(gs.type);
        auto base = b.global_addr(gs.gid, fmt ? fmt->format : IntFormat{});
        auto addr =
            gs.index
                ? b.binary(
                      vm::Op::Offset,
                      base,
                      b.integer(Integer::make({64, false, false}, gs.index)),
                      element_stride(gs.type)
                  )
                : base;
        return {{gs.type, Category::LValue, false}, vm::invalid, sym, addr};
    }

    Session::EvalExpr Session::symbol_expression(SymbolId sym, Builder& b)
    {
        if (b.lambda_outer_locals.contains(sym))
        {
            fail(
                Error::Unsupported,
                "enclosing automatic object requires lambda capture/odr-use "
                "analysis"
            );
        }
        if (active_packs_.contains(sym) || runtime_packs_.contains(sym)
            || global_packs_.contains(sym))
        {
            fail(Error::Type, "unexpanded value parameter pack");
        }
        auto& d = scopes_.get(sym);
        if (data_members_.contains(sym))
        {
            if (auto it = b.member_objects.find(sym);
                it != b.member_objects.end())
            {
                return object_expr(
                    b,
                    it->second,
                    b.objects.at(it->second).type
                );
            }
            DiagSpan dsp{};
            if (auto sr =
                    graph_->try_read({d.syntax, st::Field(st::Facet::Range)}))
            {
                if (auto* sp = sr->value.get<st::SourceSpan>())
                {
                    dsp = to_diag_span(*sp);
                }
            }
            fail_diag(
                Error::Unsupported,
                static_cast<std::uint32_t>(
                    diagnostics::ErrorCode::InternalNotImplemented
                ),
                "non-static data member '" + d.name
                    + "' requires object/access semantics (member_objects="
                    + std::to_string(b.member_objects.size())
                    + ", imm=" + std::to_string(b.immediate_context ? 1 : 0)
                    + ", params=" + std::to_string(b.parameters)
                    + ", this=" + std::to_string(b.this_object) + ")",
                dsp
            );
        }
        if (d.kind != NameKind::Variable && d.kind != NameKind::Function
            && d.kind != NameKind::Enumerator)
        {
            fail(Error::Type, "name does not denote a value");
        }
        auto type = types_.remove_reference(d.type);
        if (b.contract_predicate && d.kind == NameKind::Variable)
        {
            type = types_.qualify(type, CV::Const);
        }
        if (dependent(types_, type))
        {
            fail(Error::Type, "use of undeduced variable");
        }
        EvalExpr x{
            {type,
             d.kind == NameKind::Enumerator ? Category::PRValue
                                            : Category::LValue,
             false},
            vm::invalid,
            sym
        };
        if (d.kind == NameKind::Function)
        {
            if (auto fi = function_ids_.find(sym); fi != function_ids_.end())
            {
                x.reg = b.func_addr(fi->second);
            }
            return x;
        }
        if (auto it = reflection_pointers_.find(sym); it != reflection_pointers_.end())
        {
            x.meta_pointee = it->second;
            return x;
        }
        if (types_.get(type).kind == TypeKind::MetaInfo)
        {
            auto it = reflection_constants_.find(sym);
            if (it != reflection_constants_.end())
            {
                x.reflection = it->second;
                return x;
            }
            if (auto r = b.locals.find(sym); r != b.locals.end())
            {
                x.reg = r->second;
                return x;
            }
            fail(Error::Unsupported, "nonconstant reflection value");
        }
        if (b.immediate_context && contains(types_.get(type).cv, CV::Volatile))
        {
            x.reg = b.trap();
            return x;
        }
        if (auto it = comptime_initializers_.find(sym);
            it != comptime_initializers_.end() && !b.record_locals.contains(sym))
        {
            auto [init, scope] = it->second;
            SuppressPublish guard(*this);
            Tree definition(*graph_, d.file, opt_.max_region_nodes);
            auto initial = initializer_expression(definition, init, true);
            auto obj = allocate_object(b, type);
            initialize_object(definition, obj, initial, scope, b, initial.paren);
            b.record_locals.emplace(sym, obj);
        }
        if (auto p = b.record_locals.find(sym); p != b.record_locals.end())
        {
            x.object  = p->second;
            x.address = b.objects.at(p->second).address;
        }
        else if (
            auto p = b.reference_locals.find(sym); p != b.reference_locals.end()
        )
        {
            x.address = p->second;
        }
        else if (auto p = b.locals.find(sym); p != b.locals.end())
        {
            x.reg = p->second;
        }
        else if (
            auto gsi = global_subobjects_.find(sym);
            gsi != global_subobjects_.end()
        )
        {
            return global_subobject_expr(b, gsi->second, sym);
        }
        else if (
            auto mp = member_ptr_constants_.find(sym);
            mp != member_ptr_constants_.end()
        )
        {
            x.reg = b.integer(Integer::make({64, false, false}, mp->second));
        }
        else if (d.constant)
        {
            x.reg = b.integer(*d.constant);
        }
        else if (d.floating_constant)
        {
            x.reg = b.floating(*d.floating_constant);
        }
        else if (nullptr_constants_.contains(sym))
        {
            x.reg = b.reg();
            b.emit({.op = vm::Op::Null, .dst = x.reg});
        }
        else if (
            auto gi = global_var_ids_.find(sym); gi != global_var_ids_.end()
        )
        {
            auto gid = gi->second;
            if (types_.reference(d.type))
            {
                auto ptr_t   = types_.pointer(type);
                auto paddr   = b.global_addr(gid);
                auto sptr    = b.ptr_cast(paddr, types_.pointer(ptr_t), 0);
                auto ref_ptr = b.reg();
                b.emit({.op = vm::Op::Load, .dst = ref_ptr, .a = sptr});
                if (types_.get(type).kind == TypeKind::Record)
                {
                    return object_expr(
                        b,
                        project_object(b, type, ref_ptr),
                        type,
                        Category::LValue
                    );
                }
                if (types_.get(type).kind == TypeKind::Array)
                {
                    x.reg = ref_ptr;
                }
                else
                {
                    x.address = ref_ptr;
                }
            }
            else if (types_.get(type).kind == TypeKind::Record)
            {
                return object_expr(
                    b,
                    project_object(b, type, b.global_addr(gid)),
                    type,
                    Category::LValue
                );
            }
            else if (types_.get(type).kind == TypeKind::Array)
            {
                x.reg = b.global_addr(gid);
            }
            else
            {
                auto fmt  = types_.representation(type);
                x.address = b.global_addr(gid, fmt ? fmt->format : IntFormat{});
            }
        }
        else
        {
            x.reg = b.trap();
        }
        return x;
    }

    SymbolId Session::resolve_overload_address(
        std::uint32_t ov_id,
        TypeId        target_type
    )
    {
        if (ov_id == 0 || ov_id > overload_sets_.size())
        {
            return {};
        }
        TypeId fn_type{};
        auto   ut = types_.unqualify(target_type);
        auto&  tt = types_.get(ut);
        if (tt.kind == TypeKind::Pointer)
        {
            fn_type = tt.element;
        }
        else if (tt.kind == TypeKind::Function)
        {
            fn_type = ut;
        }
        else if (
            tt.kind == TypeKind::LReference || tt.kind == TypeKind::RReference
        )
        {
            auto  elem_u = types_.unqualify(tt.element);
            auto& et     = types_.get(elem_u);
            if (et.kind == TypeKind::Function
                && tt.kind == TypeKind::LReference)
            {
                fn_type = elem_u;
            }
            else if (
                et.kind == TypeKind::Pointer
                && (tt.kind == TypeKind::RReference
                    || (contains(types_.get(tt.element).cv, CV::Const)
                        && !contains(types_.get(tt.element).cv, CV::Volatile)))
            )
            {
                fn_type = et.element;
            }
        }
        if (!fn_type || types_.get(fn_type).kind != TypeKind::Function)
        {
            return {};
        }
        auto sig_matches = [&](TypeId cand_fn, TypeId want_fn) -> bool
        {
            auto const& a = types_.get(cand_fn);
            auto const& c = types_.get(want_fn);
            return a.kind == TypeKind::Function && c.kind == TypeKind::Function
                   && a.element == c.element && a.parameters == c.parameters
                   && a.msabi == c.msabi && a.variadic == c.variadic
                   && (a.noexcept_ == c.noexcept_
                       || (a.noexcept_ && !c.noexcept_));
        };
        auto info = overload_sets_[ov_id - 1];
        if (!info.has_explicit)
        {
            std::vector<SymbolId> direct;
            for (auto s : info.symbols)
            {
                auto const& d = scopes_.get(s);
                if (d.kind == NameKind::Function
                    && sig_matches(d.type, fn_type))
                {
                    if (!std::ranges::any_of(
                            direct,
                            [&](SymbolId x)
                            {
                                return x == s;
                            }
                        ))
                    {
                        direct.push_back(s);
                    }
                }
            }
            if (!direct.empty())
            {
                return direct.size() == 1 ? direct.front() : SymbolId{};
            }
        }
        auto const&       want_sig = types_.get(fn_type);
        std::vector<Expr> param_exprs;
        param_exprs.reserve(want_sig.parameters.size());
        for (auto pt : want_sig.parameters)
        {
            auto cat = types_.get(pt).kind == TypeKind::LReference
                           ? Category::LValue
                       : types_.get(pt).kind == TypeKind::RReference
                           ? Category::XValue
                           : Category::PRValue;
            param_exprs.push_back({types_.remove_reference(pt), cat});
        }
        std::vector<Expr> ret_fallback;
        if (param_exprs.empty())
        {
            auto rcat =
                types_.get(want_sig.element).kind == TypeKind::LReference
                    ? Category::LValue
                : types_.get(want_sig.element).kind == TypeKind::RReference
                    ? Category::XValue
                    : Category::PRValue;
            ret_fallback.push_back(
                {types_.remove_reference(want_sig.element), rcat}
            );
        }
        std::vector<std::pair<SymbolId, bool>> tmatches;
        for (auto s : info.symbols)
        {
            auto const& d = scopes_.get(s);
            if (d.kind != NameKind::Template || !d.function_template)
            {
                continue;
            }
            bool is_pack = false;
            if (auto ait = ast_function_templates_.find(s);
                ait != ast_function_templates_.end()
                && !ait->second.params.empty())
            {
                is_pack = ait->second.params.back().pack;
            }
            try
            {
                auto const& use_exprs =
                    (param_exprs.empty() && !ret_fallback.empty())
                        ? ret_fallback
                        : param_exprs;
                auto inst =
                    instantiate_function(s, use_exprs, info.explicit_args);
                if (inst && sig_matches(scopes_.get(inst).type, fn_type))
                {
                    if (!std::ranges::any_of(
                            tmatches,
                            [&](auto const& kv)
                            {
                                return kv.first == inst;
                            }
                        ))
                    {
                        tmatches.emplace_back(inst, is_pack);
                    }
                }
            }
            catch (Failure const&)
            {}
        }
        if (tmatches.size() == 1)
        {
            return tmatches.front().first;
        }
        if (tmatches.size() > 1)
        {
            std::vector<SymbolId> non_pack;
            for (auto const& [inst, is_pack] : tmatches)
            {
                if (!is_pack)
                {
                    non_pack.push_back(inst);
                }
            }
            if (non_pack.size() == 1)
            {
                return non_pack.front();
            }
        }
        return {};
    }

    Session::EvalExpr Session::fold_expression(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        auto k = tree.kids(n);
        if (k.size() != 5 && k.size() != 7)
        {
            fail(Error::Conflict, "fold expression shape");
        }
        bool   binary = k.size() == 7;
        bool   left   = tree.spelling(k[1]) == "...";
        NodeId first = left ? NodeId{} : k[1], last = left     ? k[3]
                                                      : binary ? k[5]
                                                               : NodeId{};
        auto   op = binary_operator(tree.single_spelling(k[2]));
        if (!op || *op == Operator::Assign || compound_assignment(*op))
        {
            fail(
                Error::Unsupported,
                "fold operator requires modifiable object semantics"
            );
        }
        if (binary && tree.single_spelling(k[2]) != tree.single_spelling(k[4]))
        {
            fail(Error::Type, "binary fold operators differ");
        }
        auto p = direct_pack_symbol(tree, first, scope),
             q = direct_pack_symbol(tree, last, scope);
        if (bool(p) != bool(q))
        {
            auto pack    = p ? *p : *q;
            left         = bool(q);
            NodeId init  = binary ? (left ? first : last) : NodeId{};
            auto   count = pack_size(pack);
            if (auto it = active_packs_.find(pack); it != active_packs_.end())
            {
                if (scopes_.get(pack).kind != NameKind::Variable)
                {
                    fail(Error::Type, "fold operand is a type pack");
                }
                for (auto arg : it->second)
                {
                    if (arg.kind != templates::ArgKind::Value
                        || (!types_.integral(arg.type)
                            && !types_.floating(arg.type)))
                    {
                        fail(
                            Error::Unsupported,
                            "fold requires scalar value pack"
                        );
                    }
                }
            }
            auto element = [&](std::size_t i)
            {
                return pack_element(pack, i, b);
            };
            if (!count)
            {
                if (init)
                {
                    return expression(tree, init, scope, b);
                }
                if (*op == Operator::LogicalAnd || *op == Operator::LogicalOr)
                {
                    return {
                        {types_.builtin(Builtin::Bool)},
                        b.integer(Integer::truth(*op == Operator::LogicalAnd))
                    };
                }
                if (*op == Operator::Comma)
                {
                    return {{types_.builtin(Builtin::Void)}, vm::invalid};
                }
                fail(Error::Substitution, "empty unary fold has no identity");
            }
            if (count == 1 && !init)
            {
                return element(0);
            }
            if (*op == Operator::LogicalAnd || *op == Operator::LogicalOr)
            {
                bool                       is_and = *op == Operator::LogicalAnd;
                std::vector<std::uint32_t> branches;
                auto                       result = b.reg();
                auto                       test   = [&](EvalExpr x)
                {
                    if (!types_.integral(decay(types_, x.expr.type)))
                    {
                        fail(
                            Error::Unsupported,
                            "nonintegral logical fold operand"
                        );
                    }
                    auto pc = b.emit(
                        {.op  = vm::Op::Branch,
                         .a   = value_reg(b, x),
                         .b   = b.pc() + 1,
                         .aux = b.pc() + 1}
                    );
                    if (is_and)
                    {
                        b.code[pc].b = b.pc();
                    }
                    else
                    {
                        b.code[pc].aux = b.pc();
                    }
                    branches.push_back(pc);
                };
                if (init && left)
                {
                    test(expression(tree, init, scope, b));
                }
                for (std::size_t i = 0; i < count; ++i)
                {
                    test(element(i));
                }
                if (init && !left)
                {
                    test(expression(tree, init, scope, b));
                }
                b.move(result, b.integer(Integer::truth(is_and)));
                auto jump     = b.emit({.op = vm::Op::Jump});
                auto short_pc = b.pc();
                b.move(result, b.integer(Integer::truth(!is_and)));
                auto end         = b.pc();
                b.code[jump].aux = end;
                for (auto pc : branches)
                {
                    if (is_and)
                    {
                        b.code[pc].aux = short_pc;
                    }
                    else
                    {
                        b.code[pc].b = short_pc;
                    }
                }
                return {{types_.builtin(Builtin::Bool)}, result};
            }
            if (*op == Operator::Comma)
            {
                EvalExpr result;
                if (init && left)
                {
                    result = expression(tree, init, scope, b);
                }
                for (std::size_t i = 0; i < count; ++i)
                {
                    result = element(i);
                }
                if (init && !left)
                {
                    result = expression(tree, init, scope, b);
                }
                return result;
            }
            auto combine = [&](EvalExpr x, EvalExpr y)
            {
                auto rule = rules_.binary(*op, x.expr, y.expr);
                require_binary(rule, x, y);
                if (*op == Operator::Comma)
                {
                    y.expr = rule.expression;
                    return y;
                }
                bool is_flt =
                    types_.floating(rule.left) || types_.floating(rule.right);
                if ((!types_.integral(rule.left) && !types_.floating(rule.left))
                    || (!types_.integral(rule.right)
                        && !types_.floating(rule.right))
                    || *op > Operator::GreaterEqual
                    || (is_flt && *op >= Operator::Modulo
                        && *op <= Operator::ShiftRight))
                {
                    fail(Error::Unsupported, "unsupported fold operation");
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
                    vm::Op::Shr,
                    vm::Op::Eq,
                    vm::Op::Ne,
                    vm::Op::Lt,
                    vm::Op::Le,
                    vm::Op::Gt,
                    vm::Op::Ge
                };
                return EvalExpr{
                    rule.expression,
                    b.binary(
                        ops[unsigned(*op)],
                        arithmetic_cast(b, x, rule.left),
                        arithmetic_cast(b, y, rule.right)
                    )
                };
            };
            std::size_t i      = left ? 0 : count;
            EvalExpr    result = init ? expression(tree, init, scope, b)
                                      : element(left ? i++ : --i);
            if (left)
            {
                while (i < count)
                {
                    result = combine(result, element(i++));
                }
            }
            else
            {
                while (i)
                {
                    result = combine(element(--i), result);
                }
            }
            return result;
        }
        // Generalized pattern fold expression: `(pattern, ...)` / `(init op ...
        // op pattern)`
        auto find_unexpanded_packs = [&](NodeId node) -> std::vector<SymbolId>
        {
            std::vector<SymbolId> found;
            std::set<SymbolId>    seen;
            if (!node)
            {
                return found;
            }
            auto ts = tree.tokens(node, opt_.max_region_nodes);
            for (std::size_t ti = 0; ti < ts.size(); ++ti)
            {
                if (tree.get(ts[ti]).token != Token::Identifier)
                {
                    continue;
                }
                // Skip `sizeof...(pack)` and `pack...[idx]` (indexed pack is
                // not expanded by fold)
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
                if (r.status == Status::Valid && r.symbols.size() == 1)
                {
                    auto sym = r.symbols.front();
                    if ((active_packs_.contains(sym)
                         || runtime_packs_.contains(sym)
                         || global_packs_.contains(sym))
                        && seen.insert(sym).second)
                    {
                        found.push_back(sym);
                    }
                }
            }
            return found;
        };
        auto fp = find_unexpanded_packs(first),
             lp = find_unexpanded_packs(last);
        if (fp.empty() == lp.empty())
        {
            fail(
                Error::Unsupported,
                "fold requires exactly one pack-bearing operand"
            );
        }
        left                     = !lp.empty();
        NodeId      pattern_node = left ? last : first;
        NodeId      init         = binary ? (left ? first : last) : NodeId{};
        auto&       packs        = left ? lp : fp;
        std::size_t count        = pack_size(packs.front());
        for (auto psym : packs)
        {
            if (pack_size(psym) != count)
            {
                fail(Error::Type, "mismatched pack lengths in fold expression");
            }
        }
        auto file      = tree.get(n).span.file;
        auto eval_step = [&](std::size_t idx) -> EvalExpr
        {
            SuppressPublish sp_guard(*this);
            auto            step_scope = scopes_.create(file, scope);
            struct CloseStep
            {
                Scopes& s;
                ScopeId id;
                ~CloseStep()
                {
                    s.close(id);
                }
            } close_step{scopes_, step_scope};
            for (auto psym : packs)
            {
                auto& pd = scopes_.get(psym);
                if (auto it = active_packs_.find(psym);
                    it != active_packs_.end())
                {
                    auto& arg = it->second[idx];
                    if (arg.kind == templates::ArgKind::Type)
                    {
                        scopes_.declare(
                            step_scope,
                            {pd.name,
                             NameKind::Type,
                             arg.type,
                             pd.syntax,
                             file,
                             0}
                        );
                    }
                    else if (arg.kind == templates::ArgKind::Value)
                    {
                        scopes_.declare(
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
                        );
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
                    auto pe   = pack_element(psym, idx, b);
                    auto esym = scopes_.declare(
                        step_scope,
                        {pd.name,
                         NameKind::Variable,
                         pe.expr.type,
                         pd.syntax,
                         file,
                         0}
                    );
                    if (types_.record(pe.expr.type) && pe.object != vm::invalid)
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
            return expression(tree, pattern_node, step_scope, b);
        };
        if (!count)
        {
            if (init)
            {
                return expression(tree, init, scope, b);
            }
            if (*op == Operator::LogicalAnd || *op == Operator::LogicalOr)
            {
                return {
                    {types_.builtin(Builtin::Bool)},
                    b.integer(Integer::truth(*op == Operator::LogicalAnd))
                };
            }
            if (*op == Operator::Comma)
            {
                return {{types_.builtin(Builtin::Void)}, vm::invalid};
            }
            fail(Error::Substitution, "empty unary fold has no identity");
        }
        if (count == 1 && !init)
        {
            return eval_step(0);
        }
        if (*op == Operator::LogicalAnd || *op == Operator::LogicalOr)
        {
            bool                       is_and = *op == Operator::LogicalAnd;
            std::vector<std::uint32_t> branches;
            auto                       result = b.reg();
            auto                       test   = [&](EvalExpr x)
            {
                if (!types_.integral(decay(types_, x.expr.type)))
                {
                    fail(
                        Error::Unsupported,
                        "nonintegral logical fold operand"
                    );
                }
                auto pc = b.emit(
                    {.op  = vm::Op::Branch,
                     .a   = value_reg(b, x),
                     .b   = b.pc() + 1,
                     .aux = b.pc() + 1}
                );
                if (is_and)
                {
                    b.code[pc].b = b.pc();
                }
                else
                {
                    b.code[pc].aux = b.pc();
                }
                branches.push_back(pc);
            };
            if (init && left)
            {
                test(expression(tree, init, scope, b));
            }
            for (std::size_t i = 0; i < count; ++i)
            {
                test(eval_step(i));
            }
            if (init && !left)
            {
                test(expression(tree, init, scope, b));
            }
            b.move(result, b.integer(Integer::truth(is_and)));
            auto jump     = b.emit({.op = vm::Op::Jump});
            auto short_pc = b.pc();
            b.move(result, b.integer(Integer::truth(!is_and)));
            auto end         = b.pc();
            b.code[jump].aux = end;
            for (auto pc : branches)
            {
                if (is_and)
                {
                    b.code[pc].aux = short_pc;
                }
                else
                {
                    b.code[pc].b = short_pc;
                }
            }
            return {{types_.builtin(Builtin::Bool)}, result};
        }
        if (*op == Operator::Comma)
        {
            EvalExpr result{{types_.builtin(Builtin::Void)}, vm::invalid};
            if (init && left)
            {
                result = expression(tree, init, scope, b);
            }
            for (std::size_t i = 0; i < count; ++i)
            {
                result = eval_step(i);
            }
            if (init && !left)
            {
                result = expression(tree, init, scope, b);
            }
            return result;
        }
        auto combine = [&](EvalExpr x, EvalExpr y)
        {
            auto rule = rules_.binary(*op, x.expr, y.expr);
            require_binary(rule, x, y);
            if (!types_.integral(rule.left) || !types_.integral(rule.right)
                || *op > Operator::GreaterEqual)
            {
                fail(Error::Unsupported, "non-integral fold operation");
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
                vm::Op::Shr,
                vm::Op::Eq,
                vm::Op::Ne,
                vm::Op::Lt,
                vm::Op::Le,
                vm::Op::Gt,
                vm::Op::Ge
            };
            return EvalExpr{
                rule.expression,
                b.binary(
                    ops[unsigned(*op)],
                    arithmetic_cast(b, x, rule.left),
                    arithmetic_cast(b, y, rule.right)
                )
            };
        };
        std::size_t i      = left ? 0 : count;
        EvalExpr    result = init ? expression(tree, init, scope, b)
                                  : eval_step(left ? i++ : --i);
        if (left)
        {
            while (i < count)
            {
                result = combine(result, eval_step(i++));
            }
        }
        else
        {
            while (i)
            {
                result = combine(eval_step(--i), result);
            }
        }
        return result;
    }

    std::vector<Session::EvalExpr> Session::expand_pack_argument(
        Tree&    tree,
        NodeId   pattern_node,
        ScopeId  scope,
        Builder& b
    )
    {
        if (auto direct = direct_pack_symbol(tree, pattern_node, scope))
        {
            std::vector<EvalExpr> out;
            auto                  cnt = pack_size(*direct);
            out.reserve(cnt);
            for (std::size_t i = 0; i < cnt; ++i)
            {
                out.push_back(pack_element(*direct, i, b));
            }
            return out;
        }
        std::vector<SymbolId> packs;
        std::set<SymbolId>    seen;
        auto ts = tree.tokens(pattern_node, opt_.max_region_nodes);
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
            if (r.status == Status::Valid && r.symbols.size() == 1)
            {
                auto sym = r.symbols.front();
                if ((active_packs_.contains(sym) || runtime_packs_.contains(sym)
                     || global_packs_.contains(sym))
                    && seen.insert(sym).second)
                {
                    packs.push_back(sym);
                }
            }
        }
        if (packs.empty())
        {
            fail(Error::Type, "pack expansion contains no parameter packs");
        }
        std::size_t count = pack_size(packs.front());
        for (auto psym : packs)
        {
            if (pack_size(psym) != count)
            {
                fail(
                    Error::Type,
                    "mismatched pack lengths in argument expansion"
                );
            }
        }
        auto                  file = tree.get(pattern_node).span.file;
        std::vector<EvalExpr> out;
        out.reserve(count);
        for (std::size_t idx = 0; idx < count; ++idx)
        {
            SuppressPublish sp_guard(*this);
            auto            step_scope = scopes_.create(file, scope);

            struct CloseStep
            {
                Scopes& s;
                ScopeId id;

                ~CloseStep()
                {
                    s.close(id);
                }
            } close_step{scopes_, step_scope};

            for (auto psym : packs)
            {
                auto& pd = scopes_.get(psym);
                if (auto it = active_packs_.find(psym);
                    it != active_packs_.end())
                {
                    auto& arg = it->second[idx];
                    if (arg.kind == templates::ArgKind::Type)
                    {
                        scopes_.declare(
                            step_scope,
                            {pd.name,
                             NameKind::Type,
                             arg.type,
                             pd.syntax,
                             file,
                             0}
                        );
                    }
                    else if (arg.kind == templates::ArgKind::Value)
                    {
                        scopes_.declare(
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
                        );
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
                    auto pe   = pack_element(psym, idx, b);
                    auto esym = scopes_.declare(
                        step_scope,
                        {pd.name,
                         NameKind::Variable,
                         pe.expr.type,
                         pd.syntax,
                         file,
                         0}
                    );
                    if (types_.record(pe.expr.type) && pe.object != vm::invalid)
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
            out.push_back(expression(tree, pattern_node, step_scope, b));
        }
        return out;
    }

    std::uint32_t Session::static_string(
        Builder&         b,
        Builtin          element,
        std::string_view bytes
    )
    {
        auto format = types_.integral(types_.builtin(element))->format;
        if (bytes.size() >= opt_.max_region_nodes
            || bytes.size() >= opt_.vm.registers)
        {
            fail(Error::Budget, "string literal register budget");
        }
        auto first = b.reg();
        for (std::size_t j = 0; j < bytes.size(); ++j)
        {
            (void)b.reg();
        }
        for (std::size_t j = 0; j <= bytes.size(); ++j)
        {
            b.emit(
                {.op  = vm::Op::Const,
                 .dst = first + std::uint32_t(j),
                 .immediate =
                     j == bytes.size()
                         ? 0u
                         : std::uint64_t(static_cast<unsigned char>(bytes[j])),
                 .format = format}
            );
        }
        auto dst = b.reg();
        b.emit(
            {.op     = vm::Op::StaticString,
             .dst    = dst,
             .a      = first,
             .aux    = std::uint32_t(bytes.size() + 1),
             .format = format}
        );
        return dst;
    }

    Session::EvalExpr Session::cooked_literal(
        Tree&    tree,
        NodeId   n,
        ScopeId  scope,
        Builder& b
    )
    {
        if (probe_depth_)
        {
            fail(
                Error::Unsupported,
                "literal operator in speculative constraint"
            );
        }
        auto                         text  = tree.text(n);
        auto                         token = tree.get(n).token;
        std::size_t                  split = std::string::npos;
        TypeId                       param{};
        std::uint32_t                value = vm::invalid;
        std::optional<std::uint32_t> length;
        if (token == Token::UserDefinedIntegerLiteral
            || token == Token::UserDefinedFloatingLiteral)
        {
            split = text.find('_');
            if (split == std::string::npos)
            {
                std::size_t pos = 0;
                bool        hex = false, bin = false;
                if (text.size() >= 2 && text[0] == '0'
                    && (text[1] == 'x' || text[1] == 'X'))
                {
                    hex = true;
                    pos = 2;
                }
                else if (
                    text.size() >= 2 && text[0] == '0'
                    && (text[1] == 'b' || text[1] == 'B')
                )
                {
                    bin = true;
                    pos = 2;
                }
                auto is_dig = [&](char c) -> bool
                {
                    return hex   ? ((c >= '0' && c <= '9')
                                    || (c >= 'a' && c <= 'f')
                                    || (c >= 'A' && c <= 'F'))
                           : bin ? (c == '0' || c == '1')
                                 : (c >= '0' && c <= '9');
                };
                while (pos < text.size()
                       && (is_dig(text[pos]) || text[pos] == '\''
                           || text[pos] == '.'))
                {
                    ++pos;
                }
                if (pos < text.size()
                    && ((hex && (text[pos] == 'p' || text[pos] == 'P'))
                        || (!hex && !bin
                            && (text[pos] == 'e' || text[pos] == 'E'))))
                {
                    std::size_t exp = pos + 1;
                    if (exp < text.size()
                        && (text[exp] == '+' || text[exp] == '-'))
                    {
                        ++exp;
                    }
                    if (exp < text.size() && text[exp] >= '0'
                        && text[exp] <= '9')
                    {
                        pos = exp;
                        while (pos < text.size()
                               && ((text[pos] >= '0' && text[pos] <= '9')
                                   || text[pos] == '\''))
                        {
                            ++pos;
                        }
                    }
                }
                if (pos == 0 || pos >= text.size())
                {
                    fail(Error::Unsupported, "reserved literal suffix");
                }
                split = pos;
            }
            param = token == Token::UserDefinedIntegerLiteral
                        ? types_.builtin(Builtin::ULongLong)
                        : types_.builtin(Builtin::LongDouble);
        }
        else if (token == Token::UserDefinedCharacterLiteral)
        {
            auto end = text.rfind('\'');
            if (end == std::string::npos || end + 1 == text.size())
            {
                fail(Error::Conflict, "character literal suffix");
            }
            split              = end + 1;
            auto profile       = pg::SyntaxLexerProfile(graph_->profile());
            profile.wchar_bits = types_.target().wchar_bits;
            auto core          = std::string_view(text).substr(0, split);
            auto lit = lexer::rules_detail::scan_literal(core, profile, true);
            auto v   = std::get_if<std::int64_t>(&lit.value);
            if (lit.bad() || lit.length != core.size() || !v
                || lit.type < Token::CharacterLiteral
                || lit.type > Token::CharacterLiteralWide)
            {
                fail(Error::Unsupported, "target-defined character literal");
            }
            constexpr Builtin kinds[] = {
                Builtin::Char,
                Builtin::Char8,
                Builtin::Char16,
                Builtin::Char32,
                Builtin::WChar
            };
            param = types_.builtin(
                kinds[unsigned(lit.type) - unsigned(Token::CharacterLiteral)]
            );
            value = b.integer(
                Integer::make(types_.integral(param)->format, std::uint64_t(*v))
            );
        }
        else if (token == Token::UserDefinedStringLiteral)
        {
            using namespace lexer::rules_detail;
            auto profile = pg::SyntaxLexerProfile(graph_->profile());
            auto h       = literal_head(text);
            if (!h.size || h.quote != '"'
                || (h.encoding != Encoding::Ordinary
                    && h.encoding != Encoding::Utf8))
            {
                fail(
                    Error::Unsupported,
                    "wide string literal operator not lowered"
                );
            }
            auto last = text.rfind('"');
            if (last == std::string::npos || last + 1 == text.size())
            {
                fail(Error::Conflict, "string literal suffix");
            }
            split      = last + 1;
            auto core  = std::string_view(text).substr(0, split);
            auto scan  = scan_literal(core, profile, true);
            auto bytes = std::get_if<std::string>(&scan.value);
            if (scan.bad() || scan.length != core.size() || !bytes
                || scan.type == Token::UserDefinedStringLiteral)
            {
                fail(Error::Type, "invalid cooked string literal");
            }
            auto element =
                h.encoding == Encoding::Utf8 ? Builtin::Char8 : Builtin::Char;
            param = types_.pointer(
                types_.qualify(types_.builtin(element), CV::Const)
            );
            value       = static_string(b, element, *bytes);
            auto format = types_.integral(size_type())->format;
            if (bytes->size() > mask(format.width))
            {
                fail(Error::Budget, "literal length exceeds size_t");
            }
            length = b.integer(Integer::make(format, bytes->size()));
        }
        else
        {
            fail(Error::Unsupported, "floating literal operator not lowered");
        }
        auto raw    = std::string_view(text).substr(split);
        auto suffix = lexer::rules_detail::scan_identifier(
            raw,
            pg::SyntaxLexerProfile(graph_->profile()),
            true
        );
        if (suffix.code != diagnostics::ErrorCode::Unknown
            || suffix.length != raw.size() || suffix.decoded.empty())
        {
            fail(Error::Unsupported, "literal suffix outside supported subset");
        }
        auto found = lookup(
            scope,
            "operator\"\"" + suffix.decoded,
            tree.get(n).span.range.begin
        );
        require(found.status, Error::NoCandidate);
        SymbolId selected{};
        for (auto id : found.symbols)
        {
            auto& decl = scopes_.get(id);
            if (decl.kind != NameKind::Function)
            {
                continue;
            }
            auto& sig = types_.get(decl.type);
            if (sig.parameters.size() != (length ? 2u : 1u)
                || sig.parameters.front() != param
                || (length && sig.parameters[1] != size_type()))
            {
                continue;
            }
            if (selected)
            {
                fail(Error::Ambiguous, "ambiguous literal operator");
            }
            selected = id;
        }
        if (token == Token::UserDefinedIntegerLiteral
            || token == Token::UserDefinedFloatingLiteral)
        {
            if (selected)
            {
                if (token == Token::UserDefinedFloatingLiteral)
                {
                    auto flt = floating_literal(text.substr(0, split), b);
                    value    = converted(b, flt, param);
                }
                else
                {
                    auto number = integer_literal(
                        types_,
                        text.substr(0, split) + "ULL",
                        graph_->profile().version
                            == ast::LanguageVersion::Cpp29Draft
                    );
                    value = b.integer(number.value);
                }
            }
            else
            {
                auto raw_type = types_.pointer(
                    types_.qualify(types_.builtin(Builtin::Char), CV::Const)
                );
                for (auto id : found.symbols)
                {
                    auto& d = scopes_.get(id);
                    if (d.kind != NameKind::Function)
                    {
                        continue;
                    }
                    auto& sig = types_.get(d.type);
                    if (sig.parameters.size() != 1
                        || sig.parameters.front() != raw_type)
                    {
                        continue;
                    }
                    if (selected)
                    {
                        fail(
                            Error::Ambiguous,
                            "ambiguous raw numeric literal operator"
                        );
                    }
                    selected = id;
                }
                if (selected)
                {
                    value = static_string(
                        b,
                        Builtin::Char,
                        std::string_view(text).substr(0, split)
                    );
                }
            }
        }
        if (!selected)
        {
            fail(Error::NoCandidate, "no matching literal operator");
        }
        if (immediate_functions_.contains(selected) && !b.immediate_context)
        {
            fail(Error::Unsupported, "immediate literal operator context");
        }
        auto& d              = scopes_.get(selected);
        auto  ret_type       = types_.get(d.type).element;
        bool  returns_record = !types_.reference(ret_type)
                               && types_.get(ret_type).kind == TypeKind::Record;
        std::vector<std::uint32_t> args{value};
        if (length)
        {
            args.push_back(*length);
        }
        std::uint32_t sret_obj = vm::invalid;
        if (returns_record)
        {
            sret_obj = temporary_object(b, ret_type);
            args.push_back(b.objects.at(sret_obj).address);
        }
        b.may_throw |= !types_.get(d.type).noexcept_;
        auto reg = hidden_call(b, function_ids_.at(selected), args);
        if (returns_record)
        {
            arm_destructor(b, sret_obj);
            b.temporaries.push_back(sret_obj);
            auto res = object_expr(b, sret_obj, ret_type, Category::PRValue);
            res.temporary_root = sret_obj;
            return res;
        }
        return {{ret_type}, reg, selected};
    }
}  // namespace light::sema
