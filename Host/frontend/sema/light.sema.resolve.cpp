// light::sema::Session - region resolution driver.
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
import light.npabi;

namespace light::sema
{
    namespace st  = ast::stream;
    namespace pg  = parser::generalized;
    namespace cfg = parser::cfg;
    using ast::ByteOffset;
    using ast::ByteRange;
    using st::FileId;

    // These lookups are inside repeated forest traversals. Resolve literal
    // grammar names once at compile time, even in unoptimized builds.
    static consteval cfg::Symbol grammar_symbol(std::string_view name)
    {
        auto id = cfg::Find(name);
        if (id == cfg::no_symbol)
        {
            throw "unknown grammar symbol";
        }
        return id;
    }

    bool Session::resolve_known(
        pg::StreamingParser& parser,
        FileState&           f,
        NodeId               anchor
    )
    {
        auto it = parser.find_pending(anchor);
        if (!it)
        {
            return false;
        }
        auto r     = graph_->read({anchor, st::Field(st::Facet::Range)});
        auto range = r.value.get<st::SourceSpan>();
        if (!range || !r.final())
        {
            return false;
        }
        auto source = graph_->source(range->file);
        auto start  = range->range.begin;
        auto prefix = source.copy(range->range);
        auto trim   = [](std::string_view s)
        {
            while (!s.empty()
                   && (s.front() == ' ' || s.front() == '\t'
                       || s.front() == '\r' || s.front() == '\n'))
            {
                s.remove_prefix(1);
            }
            while (!s.empty()
                   && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'
                       || s.back() == '\n'))
            {
                s.remove_suffix(1);
            }
            return s;
        };
        auto profile = pg::SyntaxLexerProfile(graph_->profile());
        auto decode  = [&](std::string_view text) -> std::optional<std::string>
        {
            auto d = lexer::rules_detail::scan_identifier(text, profile, true);
            if (d.code != diagnostics::ErrorCode::Unknown || !d.length
                || d.length != text.size())
            {
                return {};
            }
            return std::move(d.decoded);
        };
        std::vector<pg::ForestNode> tokens;
        for (auto& node : it->forest->nodes())
        {
            if (node.kind == pg::ForestKind::Token)
            {
                tokens.push_back(node);
            }
        }
        std::ranges::sort(
            tokens,
            [](auto& a, auto& b)
            {
                return std::tie(a.range.begin, a.range.length, a.token)
                       < std::tie(b.range.begin, b.range.length, b.token);
            }
        );
        tokens.erase(
            std::unique(
                tokens.begin(),
                tokens.end(),
                [](auto& a, auto& b)
                {
                    return a.range == b.range && a.token == b.token;
                }
            ),
            tokens.end()
        );
        std::map<std::string, ast::ByteRange> tt_names, concept_tt_names,
            variable_tt_names;
        if (prefix.starts_with("template"))
        {
            for (auto& node : it->forest->nodes())
            {
                if (node.kind != pg::ForestKind::Symbol)
                {
                    continue;
                }
                int tt_kind =
                    node.symbol == grammar_symbol("type-tt-parameter")       ? 0
                    : node.symbol == grammar_symbol("variable-tt-parameter") ? 1
                    : node.symbol == grammar_symbol("concept-tt-parameter")  ? 2
                                                                        : -1;
                if (tt_kind < 0)
                {
                    continue;
                }
                auto h = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto end = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (end - h < 4 || h->token != Token::KwTemplate
                    || h[1].token != Token::Less)
                {
                    continue;
                }
                std::size_t ad = 1;
                auto        q  = h + 2;
                while (q < end && ad > 0)
                {
                    if (q->token == Token::Less)
                    {
                        ++ad;
                    }
                    else if (q->token == Token::Greater)
                    {
                        --ad;
                    }
                    else if (q->token == Token::ShiftRight)
                    {
                        ad = ad >= 2 ? ad - 2 : 0;
                    }
                    ++q;
                }
                if (ad != 0 || q == end)
                {
                    continue;
                }
                if (tt_kind == 0
                    && (q->token == Token::KwClass
                        || q->token == Token::KwTypename))
                {
                    ++q;
                }
                else if (tt_kind == 1 && q->token == Token::KwAuto)
                {
                    ++q;
                }
                else if (tt_kind == 2 && q->token == Token::KwConcept)
                {
                    ++q;
                }
                else
                {
                    continue;
                }
                if (q != end && q->token == Token::Ellipsis)
                {
                    ++q;
                }
                if (q != end && q->token == Token::Identifier)
                {
                    if (auto nm = decode(source.copy(q->range)))
                    {
                        if (tt_kind == 0)
                        {
                            tt_names.emplace(*nm, q->range);
                        }
                        else if (tt_kind == 1)
                        {
                            variable_tt_names.emplace(*nm, q->range);
                        }
                        else
                        {
                            concept_tt_names.emplace(*nm, q->range);
                        }
                    }
                }
            }
        }
        std::set<std::string> template_parameters;
        if (prefix.starts_with("template"))
        {
            for (auto node : it->forest->nodes())
            {
                if (node.kind != pg::ForestKind::Symbol
                    || node.symbol != grammar_symbol("type-parameter"))
                {
                    continue;
                }
                auto text = source.copy(node.range);
                auto view = std::string_view(text);
                if (view.starts_with("typename ")
                    || view.starts_with("typename..."))
                {
                    view.remove_prefix(8);
                }
                else if (
                    view.starts_with("class ") || view.starts_with("class...")
                )
                {
                    view.remove_prefix(5);
                }
                else
                {
                    auto first = lexer::rules_detail::scan_identifier(
                        view,
                        profile,
                        true
                    );
                    if (first.code != diagnostics::ErrorCode::Unknown
                        || !first.length)
                    {
                        continue;
                    }
                    auto found = lookup(f.scope, first.decoded, start);
                    if (found.status != Status::Valid
                        || found.symbols.size() != 1
                        || !concepts_.contains(found.symbols.front()))
                    {
                        continue;
                    }
                    view.remove_prefix(first.length);
                    if (view.empty()
                        || (view.front() != ' ' && view.front() != '\t'
                            && view.front() != '\n' && view.front() != '\r'))
                    {
                        continue;
                    }
                }
                auto param = trim(view);
                if (param.starts_with("..."))
                {
                    param = trim(param.substr(3));
                }
                auto decoded =
                    lexer::rules_detail::scan_identifier(param, profile, true);
                if (decoded.code == diagnostics::ErrorCode::Unknown
                    && decoded.length && !param.empty())
                {
                    auto rest = trim(param.substr(decoded.length));
                    if (rest.empty() || rest.starts_with("="))
                    {
                        template_parameters.insert(std::move(decoded.decoded));
                    }
                }
            }
        }
        // Recognize bare named packs in a single, non-nested template head.
        // This is only name classification, not full template deduction.
        std::set<std::string> type_packs, value_packs, region_type_params,
            region_value_params;
        std::map<std::string, std::vector<ast::ByteRange>, std::less<>>
             region_type_param_scopes, region_value_param_scopes;
        auto has_region_type_param = [&](std::string_view nm,
                                         ast::ByteOffset  pos) -> bool
        {
            auto it_p = region_type_param_scopes.find(nm);
            if (it_p == region_type_param_scopes.end())
            {
                return false;
            }
            for (auto r : it_p->second)
            {
                if (pos >= r.begin && pos < r.end())
                {
                    return true;
                }
            }
            return false;
        };
        auto has_region_value_param = [&](std::string_view nm,
                                          ast::ByteOffset  pos) -> bool
        {
            auto it_p = region_value_param_scopes.find(nm);
            if (it_p == region_value_param_scopes.end())
            {
                return false;
            }
            for (auto r : it_p->second)
            {
                if (pos >= r.begin && pos < r.end())
                {
                    return true;
                }
            }
            return false;
        };
        bool simple_head = tokens.size() > 3
                           && tokens[0].token == Token::KwTemplate
                           && tokens[1].token == Token::Less;
        auto head_end    = tokens.end();
        if (simple_head)
        {
            head_end = std::find_if(
                tokens.begin() + 2,
                tokens.end(),
                [](auto& t)
                {
                    return t.token == Token::Greater || t.token == Token::Less
                           || t.token == Token::ShiftRight;
                }
            );
            simple_head =
                head_end != tokens.end() && head_end->token == Token::Greater;
        }
        if (simple_head)
        {
            for (auto q = tokens.begin() + 2; head_end - q >= 3; ++q)
            {
                if ((q != tokens.begin() + 2
                     && std::prev(q)->token != Token::Comma)
                    || std::next(q)->token != Token::Ellipsis
                    || std::next(q, 2)->token != Token::Identifier)
                {
                    continue;
                }
                auto end = std::next(q, 3);
                if (end != head_end && end->token != Token::Comma)
                {
                    continue;
                }
                auto name = decode(source.copy(std::next(q, 2)->range));
                if (!name)
                {
                    continue;
                }
                if (q->token == Token::KwClass || q->token == Token::KwTypename)
                {
                    type_packs.insert(*name);
                }
                else if (
                    q->token == Token::KwInt || q->token == Token::KwBool
                    || q->token == Token::KwChar || q->token == Token::KwLong
                    || q->token == Token::KwShort
                    || q->token == Token::KwUnsigned
                    || q->token == Token::KwSigned
                )
                {
                    value_packs.insert(*name);
                }
            }
        }
        // General scan of all template<...> and C++20 lambda ]<...> parameter
        // heads in this region.
        for (std::size_t ti = 0; ti + 2 < tokens.size(); ++ti)
        {
            bool is_lambda_head =
                (tokens[ti].token == Token::RightBracket
                 && tokens[ti + 1].token == Token::Less);
            if (!is_lambda_head
                && (tokens[ti].token != Token::KwTemplate
                    || tokens[ti + 1].token != Token::Less))
            {
                continue;
            }
            std::size_t depth = 1, tj = ti + 2;
            std::vector<std::pair<std::size_t, std::size_t>> items;
            std::size_t                                      item_start = tj;
            for (; tj < tokens.size() && depth > 0; ++tj)
            {
                auto tk = tokens[tj].token;
                if (tk == Token::Less)
                {
                    ++depth;
                }
                else if (tk == Token::Greater)
                {
                    if (--depth == 0)
                    {
                        if (tj > item_start)
                        {
                            items.push_back({item_start, tj});
                        }
                        break;
                    }
                }
                else if (tk == Token::ShiftRight)
                {
                    if (depth <= 2)
                    {
                        if (depth == 1 && tj > item_start)
                        {
                            items.push_back({item_start, tj});
                        }
                        depth = 0;
                        break;
                    }
                    depth -= 2;
                }
                else if (tk == Token::Comma && depth == 1)
                {
                    if (tj > item_start)
                    {
                        items.push_back({item_start, tj});
                    }
                    item_start = tj + 1;
                }
            }
            if (depth != 0)
            {
                continue;
            }
            if (is_lambda_head)
            {
                std::size_t after = tj + 1;
                if (after >= tokens.size())
                {
                    continue;
                }
                auto atk = tokens[after].token;
                if (atk != Token::LeftParen && atk != Token::LeftBrace
                    && atk != Token::KwMutable && atk != Token::KwConstexpr
                    && atk != Token::KwNoexcept && atk != Token::KwRequires)
                {
                    continue;
                }
            }
            ast::ByteRange pscope_range{
                tokens[ti].range.begin,
                tokens.back().range.end() - tokens[ti].range.begin
            };
            if (ti > 0)
            {
                if (!is_lambda_head)
                {
                    ast::ByteOffset best_end = 0;
                    for (auto& nd : it->forest->nodes())
                    {
                        if (nd.kind == pg::ForestKind::Symbol
                            && nd.symbol == grammar_symbol("template-declaration")
                            && nd.range.begin == tokens[ti].range.begin
                            && nd.range.end() > best_end)
                        {
                            best_end = nd.range.end();
                        }
                    }
                    if (best_end > tokens[ti].range.begin)
                    {
                        pscope_range = {
                            tokens[ti].range.begin,
                            best_end - tokens[ti].range.begin
                        };
                    }
                }
                else if (tj < tokens.size())
                {
                    ast::ByteRange best_r{};
                    for (auto& nd : it->forest->nodes())
                    {
                        if (nd.kind == pg::ForestKind::Symbol
                            && nd.symbol == grammar_symbol("lambda-expression")
                            && nd.range.begin <= tokens[ti].range.begin
                            && nd.range.end() >= tokens[tj].range.end())
                        {
                            if (!best_r.length
                                || nd.range.length < best_r.length)
                            {
                                best_r = nd.range;
                            }
                        }
                    }
                    if (best_r.length)
                    {
                        pscope_range = best_r;
                    }
                }
            }
            for (auto [a, b_end] : items)
            {
                std::size_t eq = b_end;
                for (std::size_t k = a; k < b_end; ++k)
                {
                    if (tokens[k].token == Token::Assign)
                    {
                        eq = k;
                        break;
                    }
                }
                if (eq <= a)
                {
                    continue;
                }
                bool is_type_param =
                    (tokens[a].token == Token::KwClass
                     || tokens[a].token == Token::KwTypename);
                if (!is_type_param
                    && (tokens[a].token == Token::Identifier
                        || tokens[a].token == Token::ScopeResolution))
                {
                    std::vector<std::string> cchain;
                    std::size_t              ci   = a;
                    bool                     cabs = false;
                    if (tokens[ci].token == Token::ScopeResolution)
                    {
                        cabs = true;
                        ++ci;
                    }
                    while (ci < eq && tokens[ci].token == Token::Identifier)
                    {
                        if (auto nm = decode(source.copy(tokens[ci].range)))
                        {
                            cchain.push_back(*nm);
                        }
                        else
                        {
                            cchain.clear();
                            break;
                        }
                        ++ci;
                        if (ci < eq
                            && tokens[ci].token == Token::ScopeResolution)
                        {
                            ++ci;
                            continue;
                        }
                        break;
                    }
                    if (!cchain.empty() && ci < eq)
                    {
                        auto cf =
                            qualified_lookup(f.scope, cchain, start + 1, cabs);
                        if (cf.status == Status::Valid && cf.symbols.size() == 1
                            && concepts_.contains(cf.symbols.front()))
                        {
                            is_type_param = true;
                        }
                    }
                }
                bool param_pack = false;
                for (std::size_t k = a; k < eq; ++k)
                {
                    if (tokens[k].token == Token::Ellipsis)
                    {
                        param_pack = true;
                        break;
                    }
                }
                if (is_type_param)
                {
                    if (eq >= a + 2
                        && tokens[eq - 1].token == Token::Identifier)
                    {
                        if (auto nm = decode(source.copy(tokens[eq - 1].range)))
                        {
                            region_type_params.insert(*nm);
                            region_type_param_scopes[*nm].push_back(
                                pscope_range
                            );
                            template_parameters.insert(*nm);
                            if (param_pack)
                            {
                                type_packs.insert(*nm);
                            }
                        }
                    }
                }
                else if (tokens[a].token != Token::KwTemplate)
                {
                    // Non-type template parameter (e.g. `T V`, `bool B`,
                    // `size_t N`, `auto Ptr`, `std::size_t... Is`)
                    if (eq >= a + 2
                        && tokens[eq - 1].token == Token::Identifier)
                    {
                        if (auto nm = decode(source.copy(tokens[eq - 1].range)))
                        {
                            region_value_params.insert(*nm);
                            region_value_param_scopes[*nm].push_back(
                                pscope_range
                            );
                            if (param_pack)
                            {
                                value_packs.insert(*nm);
                            }
                        }
                    }
                }
            }
        }
        // A single explicitly typed reflection parameter can introduce a value
        // name. The type must be a previously established, unqualified MetaInfo
        // alias. Do not infer this fact from the spelling of a library name.
        std::optional<std::pair<ast::ByteRange, ast::ByteRange>> meta_head;
        std::string                                              meta_parameter;
        auto known_meta_type = [&](pg::ForestNode const& token)
        {
            if (token.token != Token::Identifier)
            {
                return false;
            }
            auto name = decode(source.copy(token.range));
            if (!name)
            {
                return false;
            }
            auto found = lookup(f.scope, *name, start + 1);
            return found.status == Status::Valid && found.symbols.size() == 1
                   && scopes_.get(found.symbols.front()).kind == NameKind::Type
                   && types_.get(scopes_.get(found.symbols.front()).type).kind
                          == TypeKind::MetaInfo;
        };
        if (simple_head && head_end - tokens.begin() >= 4
            && tokens[3].token == Token::Identifier
            && known_meta_type(tokens[2])
            && source.copy(tokens[2].range) != source.copy(tokens[3].range)
            && (head_end == tokens.begin() + 4
                || (head_end == tokens.begin() + 7
                    && tokens[4].token == Token::Assign
                    && tokens[5].token == Token::Reflect)))
        {
            auto n = decode(source.copy(tokens[3].range));
            if (n)
            {
                meta_head      = std::pair{tokens[2].range, tokens[3].range};
                meta_parameter = *n;
            }
        }
        if (simple_head && native_std_ && !meta_head)
        {
            auto q        = tokens.begin() + 2;
            bool absolute = false;
            if (q != head_end && q->token == Token::ScopeResolution)
            {
                absolute = true;
                ++q;
            }
            auto                     first = q;
            std::vector<std::string> chain;
            while (q != head_end && q->token == Token::Identifier)
            {
                auto d = decode(source.copy(q->range));
                if (!d)
                {
                    break;
                }
                chain.push_back(*d);
                ++q;
                if (q == head_end || q->token != Token::ScopeResolution)
                {
                    break;
                }
                ++q;
            }
            if (chain.size() > 1 && q != head_end
                && q->token == Token::Identifier
                && (q + 1 == head_end
                    || (head_end - q == 4 && q[1].token == Token::Assign
                        && q[2].token == Token::Reflect)))
            {
                auto root = qualified_lookup(
                    f.scope,
                    std::span<std::string const>(chain).first(1),
                    start + 1,
                    absolute
                );
                auto found =
                    qualified_lookup(f.scope, chain, start + 1, absolute);
                if (root.status == Status::Valid
                    && root.symbols == std::vector<SymbolId>{native_std_}
                    && found.status == Status::Valid
                    && found.symbols.size() == 1)
                {
                    auto& d = scopes_.get(found.symbols.front());
                    if (d.kind == NameKind::Type
                        && types_.get(d.type).kind == TypeKind::MetaInfo)
                    {
                        auto n = decode(source.copy(q->range));
                        if (n)
                        {
                            meta_head      = std::pair{first->range, q->range};
                            meta_parameter = *n;
                        }
                    }
                }
            }
        }
        // Prove a narrow variable-template region before using its local
        // parameter names to resolve ambiguous template arguments. No
        // nested declarations, lambdas or dependent parameter defaults.
        std::map<std::string, NameKind> simple_variable_parameters;
        auto                            variable_initializer = tokens.end();
        std::string                     variable_name;
        auto                            var_after_head =
            head_end != tokens.end() ? std::next(head_end) : tokens.end();
        if (var_after_head != tokens.end()
            && var_after_head->token == Token::KwInline)
        {
            ++var_after_head;
        }
        if (simple_head && var_after_head != tokens.end()
            && tokens.end() - var_after_head >= 5
            && var_after_head->token == Token::KwConstexpr
            && tokens.back().token == Token::Semicolon
            && !it->forest->contains("function-definition")
            && !it->forest->contains("class-specifier")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression"))
        {
            auto scalar_token = [](Token t)
            {
                return t == Token::KwInt || t == Token::KwBool
                       || t == Token::KwChar || t == Token::KwLong
                       || t == Token::KwShort || t == Token::KwUnsigned
                       || t == Token::KwSigned || t == Token::KwFloat
                       || t == Token::KwDouble;
            };
            bool shape = true;
            auto h     = tokens.begin() + 2;
            while (shape && h != head_end)
            {
                if (head_end - h >= 3 && h[1].token == Token::Ellipsis
                    && h[2].token == Token::Identifier
                    && (h->token == Token::KwClass
                        || h->token == Token::KwTypename))
                {
                    auto name = decode(source.copy(h[2].range));
                    if (!name
                        || !simple_variable_parameters
                                .emplace(*name, NameKind::Type)
                                .second)
                    {
                        shape = false;
                        break;
                    }
                    h += 3;
                    if (h == head_end)
                    {
                        break;
                    }
                    if (h->token != Token::Comma || ++h == head_end)
                    {
                        shape = false;
                        break;
                    }
                    continue;
                }
                if (head_end - h < 2 || h[1].token != Token::Identifier)
                {
                    shape = false;
                    break;
                }
                auto name = decode(source.copy(h[1].range));
                auto kind =
                    h->token == Token::KwClass || h->token == Token::KwTypename
                        ? NameKind::Type
                        : NameKind::Variable;
                if (!name
                    || (kind == NameKind::Variable
                        && ((!scalar_token(h->token)
                             && !(h == tokens.begin() + 2 && meta_head))
                            || h->token == Token::KwFloat
                            || h->token == Token::KwDouble))
                    || !simple_variable_parameters.emplace(*name, kind).second)
                {
                    shape = false;
                    break;
                }
                h += 2;
                if (h == head_end)
                {
                    break;
                }
                if (h->token != Token::Comma || ++h == head_end)
                {
                    shape = false;
                    break;
                }
            }
            auto d = var_after_head + 1;
            while (d != tokens.end() && scalar_token(d->token))
            {
                ++d;
            }
            if (d == var_after_head + 1 || tokens.end() - d < 4
                || d->token != Token::Identifier || d[1].token != Token::Assign)
            {
                shape = false;
            }
            if (shape)
            {
                auto name = decode(source.copy(d->range));
                if (!name || simple_variable_parameters.contains(*name))
                {
                    shape = false;
                }
                else
                {
                    variable_name = *name;
                }
            }
            if (shape)
            {
                for (auto q = d + 2; q != std::prev(tokens.end()); ++q)
                {
                    auto t = q->token;
                    if (t == Token::LeftBrace || t == Token::RightBrace
                        || t == Token::LeftBracket || t == Token::RightBracket
                        || t == Token::KwTemplate || t == Token::KwClass
                        || t == Token::KwStruct || t == Token::KwUnion
                        || t == Token::KwEnum || t == Token::KwUsing
                        || t == Token::KwTypedef || t == Token::KwRequires
                        || t == Token::Semicolon)
                    {
                        shape = false;
                        break;
                    }
                }
            }
            if (shape)
            {
                variable_initializer = d + 2;
            }
            else
            {
                simple_variable_parameters.clear();
            }
        }
        // A conservative region-local name-introduction index. Any possible
        // declarator in the forest can shadow a surrounding binding. Do not
        // rely on the number of earlier identifier occurrences (calls are
        // not declarations).
        std::vector<ast::ByteRange> possible_declarations;
        ast::ByteRange              own_function{};
        bool                        has_own_function = false;
        std::map<std::string, std::vector<ast::ByteRange>, std::less<>>
             potential_names;
        bool template_function_region =
            prefix.starts_with("template")
            && (it->forest->contains("function-definition")
                || (it->forest->contains("init-declarator")
                    && it->forest->contains("parameters-and-qualifiers")
                    && !tokens.empty()
                    && tokens.back().token == Token::Semicolon))
            && std::size_t(
                   std::ranges::count_if(
                       tokens,
                       [](auto& t)
                       {
                           return t.token == Token::KwTemplate;
                       }
                   )
               ) == 1 + concept_tt_names.size() + variable_tt_names.size()
            && !it->forest->contains("class-specifier")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && !it->forest->contains("structured-binding-declaration")
            && std::ranges::none_of(
                tokens,
                [](auto& t)
                {
                    return t.token == Token::KwUsing
                           || t.token == Token::KwNamespace
                           || t.token == Token::KwEnum
                           || t.token == Token::KwTypedef;
                }
            );
        bool has_non_expansion_template_top = false;
        for (std::size_t ti = 0; ti < tokens.size(); ++ti)
        {
            if (tokens[ti].token == Token::KwTemplate
                && (ti + 1 >= tokens.size()
                    || tokens[ti + 1].token != Token::KwFor))
            {
                has_non_expansion_template_top = true;
                break;
            }
        }
        bool plain_function_region =
            (it->forest->contains("function-definition")
             || (prefix.starts_with("consteval")
                 && it->forest->contains("consteval-block-declaration")))
            && !it->forest->contains("class-specifier")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && !has_non_expansion_template_top
            && std::ranges::none_of(
                tokens,
                [&](auto& t)
                {
                    return t.token == Token::KwUsing
                           || t.token == Token::KwNamespace
                           || t.token == Token::KwEnum
                           || t.token == Token::KwTypedef;
                }
            );
        // In a single ordinary class without nested declarations, classify
        // simple type uses only when no possible declarator shadows them.
        auto                     class_body = tokens.end();
        std::vector<std::string> simple_bases;
        std::size_t const        top_off =
            (!tokens.empty() && tokens[0].token == Token::KwExport) ? 1u : 0u;
        // The injected class name follows any class-head attributes.
        // Constructor disambiguation must use that name, not the first '['.
        auto SkipAttributes = [&](std::size_t Index)
        {
            while (Index + 1 < tokens.size()
                   && tokens[Index].token == Token::LeftBracket
                   && tokens[Index + 1].token == Token::LeftBracket)
            {
                unsigned Depth = 0;
                do
                {
                    auto Kind = tokens[Index++].token;
                    if (Kind == Token::LeftBracket)
                        ++Depth;
                    else if (Kind == Token::RightBracket)
                        --Depth;
                } while (Depth && Index < tokens.size());
            }
            return Index;
        };
        auto ClassName = SkipAttributes(top_off + 1);
        if (tokens.size() > ClassName + 2
            && (tokens[top_off].token == Token::KwClass
                || tokens[top_off].token == Token::KwStruct)
            && tokens[ClassName].token == Token::Identifier)
        {
            auto q = tokens.begin() + ClassName + 1;
            if (q != tokens.end() && q->token == Token::Identifier
                && source.copy(q->range) == "final")
            {
                ++q;
            }
            if (q == tokens.end())
            {
            }
            else if (q->token == Token::LeftBrace)
            {
                class_body = q;
            }
            else if (q->token == Token::Colon)
            {
                ++q;
                while (q != tokens.end())
                {
                    bool access_seen = false, virtual_seen = false;
                    while (q != tokens.end())
                    {
                        if (q->token == Token::KwVirtual && !virtual_seen)
                        {
                            virtual_seen = true;
                            ++q;
                        }
                        else if (
                            (q->token == Token::KwPublic
                             || q->token == Token::KwProtected
                             || q->token == Token::KwPrivate)
                            && !access_seen
                        )
                        {
                            access_seen = true;
                            ++q;
                        }
                        else
                        {
                            break;
                        }
                    }
                    if (q == tokens.end() || q->token != Token::Identifier)
                    {
                        break;
                    }
                    auto name = decode(source.copy(q->range));
                    if (!name)
                    {
                        break;
                    }
                    simple_bases.push_back(*name);
                    ++q;
                    if (q == tokens.end())
                    {
                        break;
                    }
                    if (q->token == Token::LeftBrace)
                    {
                        class_body = q;
                        break;
                    }
                    if (q->token != Token::Comma)
                    {
                        break;
                    }
                    ++q;
                }
            }
        }
        std::map<std::string, ast::ByteOffset, std::less<>> local_type_aliases;
        std::map<std::string, ast::ByteOffset, std::less<>>
            local_alias_templates;
        std::map<std::string, std::vector<ast::ByteRange>, std::less<>>
            local_value_scopes;
        {
            std::vector<std::size_t>     brace_stack;
            std::vector<ast::ByteOffset> match_end(
                tokens.size(),
                tokens.empty() ? 0 : tokens.back().range.end()
            );
            for (std::size_t ti = 0; ti < tokens.size(); ++ti)
            {
                if (tokens[ti].token == Token::LeftBrace)
                {
                    brace_stack.push_back(ti);
                }
                else if (
                    tokens[ti].token == Token::RightBrace
                    && !brace_stack.empty()
                )
                {
                    match_end[brace_stack.back()] = tokens[ti].range.end();
                    brace_stack.pop_back();
                }
            }
            std::vector<ast::ByteOffset> end_stack{
                tokens.empty() ? 0 : tokens.back().range.end()
            };
            for (std::size_t ti = 0; ti + 1 < tokens.size(); ++ti)
            {
                if (tokens[ti].token == Token::LeftBrace)
                {
                    end_stack.push_back(match_end[ti]);
                    continue;
                }
                if (tokens[ti].token == Token::RightBrace)
                {
                    if (end_stack.size() > 1)
                    {
                        end_stack.pop_back();
                    }
                    continue;
                }
                if (tokens[ti].token == Token::Identifier
                    && (tokens[ti + 1].token == Token::Assign
                        || tokens[ti + 1].token == Token::LeftBrace)
                    && ti >= 1)
                {
                    auto ptk = tokens[ti - 1].token;
                    bool prev_is_type_or_ptr =
                        (ptk == Token::Identifier || ptk == Token::Greater
                         || ptk == Token::Star
                         || source.copy(tokens[ti - 1].range) == "&"
                         || source.copy(tokens[ti - 1].range) == "&&"
                         || ptk == Token::KwAuto || ptk == Token::KwBool
                         || ptk == Token::KwChar || ptk == Token::KwChar8T
                         || ptk == Token::KwChar16T || ptk == Token::KwChar32T
                         || ptk == Token::KwWcharT || ptk == Token::KwShort
                         || ptk == Token::KwInt || ptk == Token::KwLong
                         || ptk == Token::KwSigned || ptk == Token::KwUnsigned
                         || ptk == Token::KwFloat || ptk == Token::KwDouble);
                    if (prev_is_type_or_ptr)
                    {
                        bool is_using_or_ns = false;
                        for (std::size_t bk = ti; bk > 0; --bk)
                        {
                            auto btk = tokens[bk - 1].token;
                            if (btk == Token::Semicolon
                                || btk == Token::LeftBrace
                                || btk == Token::RightBrace)
                            {
                                break;
                            }
                            if (btk == Token::KwUsing || btk == Token::KwTypedef
                                || btk == Token::KwConcept
                                || btk == Token::KwTemplate
                                || btk == Token::KwNamespace
                                || btk == Token::KwClass
                                || btk == Token::KwStruct
                                || btk == Token::KwUnion
                                || btk == Token::KwEnum)
                            {
                                is_using_or_ns = true;
                                break;
                            }
                        }
                        if (!is_using_or_ns)
                        {
                            if (auto nm = decode(source.copy(tokens[ti].range)))
                            {
                                auto vbeg = tokens[ti].range.end();
                                auto vend = end_stack.back();
                                if (vend > vbeg)
                                {
                                    local_value_scopes[*nm].push_back(
                                        {vbeg, vend - vbeg}
                                    );
                                }
                            }
                        }
                    }
                }
            }
        }
        // Function/method parameters declared inside `(params)
        // [const/volatile/&/&&] noexcept/requires/->` are in scope in trailing
        // `noexcept(...)`, `requires`, and trailing return types.
        for (std::size_t ti = 0; ti < tokens.size(); ++ti)
        {
            if (tokens[ti].token != Token::LeftParen)
            {
                continue;
            }
            if (ti > 0
                && (tokens[ti - 1].token == Token::KwIf
                    || tokens[ti - 1].token == Token::KwWhile
                    || tokens[ti - 1].token == Token::KwFor
                    || tokens[ti - 1].token == Token::KwSwitch
                    || tokens[ti - 1].token == Token::KwCatch
                    || tokens[ti - 1].token == Token::KwNoexcept
                    || tokens[ti - 1].token == Token::KwRequires
                    || tokens[ti - 1].token == Token::KwDecltype
                    || tokens[ti - 1].token == Token::KwSizeof
                    || tokens[ti - 1].token == Token::KwAlignof
                    || tokens[ti - 1].token == Token::KwTypeid
                    || tokens[ti - 1].token == Token::KwExplicit))
            {
                continue;
            }
            std::size_t rp = ti + 1;
            int         pd = 1;
            while (rp < tokens.size() && pd > 0)
            {
                if (tokens[rp].token == Token::LeftParen)
                {
                    ++pd;
                }
                else if (tokens[rp].token == Token::RightParen)
                {
                    --pd;
                }
                if (pd > 0)
                {
                    ++rp;
                }
            }
            if (pd != 0 || rp >= tokens.size())
            {
                continue;
            }
            std::size_t tr = rp + 1;
            while (tr < tokens.size()
                   && (tokens[tr].token == Token::KwConst
                       || tokens[tr].token == Token::KwVolatile
                       || tokens[tr].token == Token::BitwiseAnd
                       || tokens[tr].token == Token::LogicalAnd))
            {
                ++tr;
            }
            if (tr >= tokens.size()
                || (tokens[tr].token != Token::KwNoexcept
                    && tokens[tr].token != Token::Arrow
                    && tokens[tr].token != Token::KwRequires))
            {
                continue;
            }
            std::size_t sig_end = rp + 1;
            int         tp = 0, tb = 0;
            while (sig_end < tokens.size())
            {
                auto tk = tokens[sig_end].token;
                if (tk == Token::LeftParen)
                {
                    ++tp;
                }
                else if (tk == Token::RightParen)
                {
                    if (tp)
                    {
                        --tp;
                    }
                }
                else if (tk == Token::LeftBracket)
                {
                    ++tb;
                }
                else if (tk == Token::RightBracket)
                {
                    if (tb)
                    {
                        --tb;
                    }
                }
                else if (
                    !tp && !tb
                    && (tk == Token::LeftBrace || tk == Token::Semicolon)
                )
                {
                    break;
                }
                ++sig_end;
            }
            if (sig_end <= rp + 1 || sig_end >= tokens.size())
            {
                continue;
            }
            auto        vend = tokens[sig_end].range.begin;
            auto        vbeg = tokens[rp].range.end();
            int         ad = 0, np = 0, nb = 0;
            std::size_t chunk_start = ti + 1;
            for (std::size_t j = ti + 1; j <= rp; ++j)
            {
                auto tk = tokens[j].token;
                if (j < rp)
                {
                    if (tk == Token::LeftParen)
                    {
                        ++np;
                    }
                    else if (tk == Token::RightParen && np)
                    {
                        --np;
                    }
                    else if (tk == Token::LeftBracket)
                    {
                        ++nb;
                    }
                    else if (tk == Token::RightBracket && nb)
                    {
                        --nb;
                    }
                    else if (
                        tk == Token::Less && j > ti + 1
                        && (tokens[j - 1].token == Token::Identifier
                            || tokens[j - 1].token == Token::ScopeResolution)
                    )
                    {
                        ++ad;
                    }
                    else if (ad > 0 && tk == Token::Greater)
                    {
                        --ad;
                    }
                    else if (ad > 0 && tk == Token::ShiftRight)
                    {
                        ad = ad >= 2 ? ad - 2 : 0;
                    }
                }
                if (j == rp || (tk == Token::Comma && !np && !nb && !ad))
                {
                    std::size_t pend = j;
                    for (std::size_t k = chunk_start; k < j; ++k)
                    {
                        if (tokens[k].token == Token::Assign)
                        {
                            pend = k;
                            break;
                        }
                    }
                    if (pend >= chunk_start + 2
                        && tokens[pend - 1].token == Token::Identifier)
                    {
                        if (auto nm =
                                decode(source.copy(tokens[pend - 1].range)))
                        {
                            local_value_scopes[*nm].push_back(
                                {vbeg, vend - vbeg}
                            );
                        }
                    }
                    chunk_start = j + 1;
                }
            }
        }
        auto has_local_value = [&](std::string_view nm,
                                   ast::ByteOffset  pos) -> bool
        {
            auto it_v = local_value_scopes.find(nm);
            if (it_v == local_value_scopes.end())
            {
                return false;
            }
            for (auto r : it_v->second)
            {
                if (pos >= r.begin && pos < r.end())
                {
                    return true;
                }
            }
            return false;
        };
        for (std::size_t ti = 0; ti + 2 < tokens.size(); ++ti)
        {
            if (tokens[ti].token == Token::KwUsing
                && tokens[ti + 1].token == Token::Identifier
                && tokens[ti + 2].token == Token::Assign)
            {
                bool is_tpl_alias = false;
                if (ti >= 2
                    && (tokens[ti - 1].token == Token::Greater
                        || tokens[ti - 1].token == Token::ShiftRight))
                {
                    is_tpl_alias = true;
                }
                if (auto nm = decode(source.copy(tokens[ti + 1].range)))
                {
                    if (is_tpl_alias)
                    {
                        local_alias_templates.try_emplace(
                            *nm,
                            tokens[ti + 1].range.end()
                        );
                    }
                    else
                    {
                        local_type_aliases.try_emplace(
                            *nm,
                            tokens[ti + 1].range.end()
                        );
                    }
                }
            }
        }
        bool plain_class_region =
            class_body != tokens.end() && tokens.size() > ClassName + 2
            && (tokens[top_off].token == Token::KwClass
                || tokens[top_off].token == Token::KwStruct)
            && tokens[ClassName].token == Token::Identifier
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && !it->forest->contains("structured-binding-declaration")
            && std::ranges::none_of(
                tokens,
                [](auto& t)
                {
                    return t.token == Token::KwUsing
                           || t.token == Token::KwNamespace
                           || t.token == Token::KwTemplate
                           || t.token == Token::KwEnum
                           || t.token == Token::KwTypedef;
                }
            );
        bool concept_region =
            it->forest->contains("concept-definition")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("class-specifier")
            && std::size_t(
                   std::ranges::count_if(
                       tokens,
                       [](auto& t)
                       {
                           return t.token == Token::KwTemplate;
                       }
                   )
               ) == 1 + concept_tt_names.size() + variable_tt_names.size();
        std::vector<std::string> ns_chain;
        bool                     ns_header_ok = false;
        if (tokens.size() > top_off + 3
            && tokens[top_off].token == Token::KwNamespace)
        {
            auto k = top_off + 1;
            while (k < tokens.size() && tokens[k].token == Token::Identifier)
            {
                if (auto d = decode(source.copy(tokens[k].range)))
                {
                    ns_chain.push_back(*d);
                }
                else
                {
                    ns_chain.clear();
                    break;
                }
                ++k;
                if (k < tokens.size()
                    && tokens[k].token == Token::ScopeResolution)
                {
                    ++k;
                    continue;
                }
                if (k < tokens.size() && tokens[k].token == Token::LeftBrace)
                {
                    ns_header_ok = !ns_chain.empty();
                    break;
                }
                break;
            }
        }
        bool simple_namespace_region =
            ns_header_ok && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && std::ranges::none_of(
                tokens,
                [](auto& t)
                {
                    return t.token == Token::KwTemplate
                           || t.token == Token::KwTypedef;
                }
            );
        if (template_function_region || concept_region || plain_function_region
            || plain_class_region || simple_namespace_region)
        {
            std::vector<ast::ByteRange> conversion_ids;
            for (auto& node : it->forest->nodes())
            {
                if (node.kind != pg::ForestKind::Symbol)
                {
                    continue;
                }
                if (node.symbol == grammar_symbol("declarator-id")
                    || node.symbol == grammar_symbol("sb-identifier"))
                {
                    possible_declarations.push_back(node.range);
                }
                else if (node.symbol == grammar_symbol("conversion-function-id"))
                {
                    conversion_ids.push_back(node.range);
                }
            }
            std::ranges::sort(
                possible_declarations,
                [](auto a, auto b)
                {
                    return std::tie(a.begin, a.length)
                           < std::tie(b.begin, b.length);
                }
            );
            possible_declarations.erase(
                std::unique(
                    possible_declarations.begin(),
                    possible_declarations.end()
                ),
                possible_declarations.end()
            );
            // A simple outer function name is an unqualified declarator-id
            // followed by '(' at parenthesis depth zero before the body.
            // Multiple possible heads are deliberately left unresolved.
            std::size_t parens = 0, heads = 0;
            for (std::size_t j = 0; j + 1 < tokens.size(); ++j)
            {
                auto& token = tokens[j];
                if (token.token == Token::LeftBrace)
                {
                    break;
                }
                if (!parens && token.token == Token::Identifier
                    && tokens[j + 1].token == Token::LeftParen
                    && std::ranges::binary_search(
                        possible_declarations,
                        token.range,
                        [](auto a, auto b)
                        {
                            return std::tie(a.begin, a.length)
                                   < std::tie(b.begin, b.length);
                        }
                    ))
                {
                    ++heads;
                    own_function = token.range;
                }
                if (token.token == Token::LeftParen)
                {
                    ++parens;
                }
                else if (token.token == Token::RightParen)
                {
                    if (!parens)
                    {
                        heads = 2;
                        break;
                    }
                    --parens;
                }
            }
            has_own_function = heads == 1;
            std::size_t work = 0;
            for (auto range : possible_declarations)
            {
                auto jt = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                bool has_qual = false;
                for (auto qt = jt;
                     qt != tokens.end() && qt->range.begin < range.end();
                     ++qt)
                {
                    if (++work > opt_.max_region_nodes)
                    {
                        template_function_region = false;
                        concept_region           = false;
                        plain_function_region    = false;
                        plain_class_region       = false;
                        simple_namespace_region  = false;
                        break;
                    }
                    if (qt->token == Token::ScopeResolution)
                    {
                        has_qual = true;
                        break;
                    }
                }
                if (!template_function_region && !concept_region
                    && !plain_function_region && !plain_class_region
                    && !simple_namespace_region)
                {
                    break;
                }
                if (has_qual)
                {
                    continue;
                }
                for (; jt != tokens.end() && jt->range.begin < range.end();
                     ++jt)
                {
                    if (++work > opt_.max_region_nodes)
                    {
                        template_function_region = false;
                        concept_region           = false;
                        plain_function_region    = false;
                        plain_class_region       = false;
                        simple_namespace_region  = false;
                        break;
                    }
                    if (jt->token == Token::Identifier
                        && jt->range.end() <= range.end()
                        && (std::next(jt) == tokens.end()
                            || std::next(jt)->token != Token::ScopeResolution)
                        && std::ranges::none_of(
                            conversion_ids,
                            [&](auto cr)
                            {
                                return jt->range.begin >= cr.begin
                                       && jt->range.end() <= cr.end();
                            }
                        ))
                    {
                        if (auto d = decode(source.copy(jt->range)))
                        {
                            potential_names[*d].push_back(jt->range);
                        }
                    }
                }
                if (!template_function_region && !concept_region
                    && !plain_function_region && !plain_class_region
                    && !simple_namespace_region)
                {
                    break;
                }
            }
            for (auto& [_, ranges] : potential_names)
            {
                std::ranges::sort(
                    ranges,
                    [](auto a, auto b)
                    {
                        return std::tie(a.begin, a.length)
                               < std::tie(b.begin, b.length);
                    }
                );
                ranges.erase(
                    std::unique(ranges.begin(), ranges.end()),
                    ranges.end()
                );
            }
        }
        // The namespace's lexical head and ordinary nominal declarations are
        // available before its complete region is materialized. These facts
        // are evidence for syntax selection only, never committed symbols.
        ScopeId evidence_scope = f.scope;
        std::map<std::string, std::pair<NameKind, ast::ByteRange>, std::less<>>
            region_names;
        std::map<
            std::string,
            std::map<
                std::string,
                std::pair<NameKind, ast::ByteRange>,
                std::less<>>,
            std::less<>>
            nested_ns_names;
        if (simple_namespace_region)
        {
            auto ns = qualified_lookup(f.scope, ns_chain, start);
            if (ns.status == Status::Valid && ns.symbols.size() == 1
                && scopes_.get(ns.symbols[0]).kind == NameKind::Namespace)
            {
                evidence_scope = scopes_.get(ns.symbols[0]).member_scope;
            }
            std::size_t braces = 0, parens = 0;
            std::string cur_nested_ns, pending_nested_ns;
            for (std::size_t j = 0; j + 1 < tokens.size(); ++j)
            {
                auto tok = tokens[j].token;
                if (tok == Token::LeftBrace)
                {
                    if (braces == 1 && !pending_nested_ns.empty())
                    {
                        cur_nested_ns = std::move(pending_nested_ns);
                        pending_nested_ns.clear();
                    }
                    ++braces;
                    continue;
                }
                if (tok == Token::RightBrace)
                {
                    if (braces == 2)
                    {
                        cur_nested_ns.clear();
                    }
                    if (braces)
                    {
                        --braces;
                    }
                    continue;
                }
                if (tok == Token::LeftParen)
                {
                    ++parens;
                    continue;
                }
                if (tok == Token::RightParen)
                {
                    if (parens)
                    {
                        --parens;
                    }
                    continue;
                }
                if (parens)
                {
                    continue;
                }
                if (braces == 1)
                {
                    auto n = j + 1;
                    if (tok == Token::KwEnum
                        && (tokens[n].token == Token::KwClass
                            || tokens[n].token == Token::KwStruct))
                    {
                        ++n;
                    }
                    if (tok == Token::KwNamespace && j + 2 < tokens.size()
                        && tokens[j + 1].token == Token::Identifier
                        && tokens[j + 2].token == Token::LeftBrace)
                    {
                        if (auto name =
                                decode(source.copy(tokens[j + 1].range)))
                        {
                            region_names.emplace(
                                *name,
                                std::pair{
                                    NameKind::Namespace,
                                    tokens[j + 1].range
                                }
                            );
                            pending_nested_ns = *name;
                        }
                    }
                    else if (
                        (tok == Token::KwStruct || tok == Token::KwClass
                         || tok == Token::KwUnion || tok == Token::KwEnum)
                        && n + 1 < tokens.size()
                        && tokens[n].token == Token::Identifier
                        && (tokens[n + 1].token == Token::LeftBrace
                            || tokens[n + 1].token == Token::Colon
                            || tokens[n + 1].token == Token::Semicolon
                            || (tokens[n + 1].token == Token::Identifier
                                && source.copy(tokens[n + 1].range) == "final"))
                    )
                    {
                        if (auto name = decode(source.copy(tokens[n].range)))
                        {
                            region_names.emplace(
                                *name,
                                std::pair{NameKind::Type, tokens[n].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::KwUsing && j + 2 < tokens.size()
                        && tokens[j + 1].token == Token::Identifier
                        && tokens[j + 2].token == Token::Assign
                    )
                    {
                        if (auto name =
                                decode(source.copy(tokens[j + 1].range)))
                        {
                            region_names.emplace(
                                *name,
                                std::pair{NameKind::Type, tokens[j + 1].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::Identifier
                        && tokens[j + 1].token == Token::LeftParen
                        && std::ranges::binary_search(
                            possible_declarations,
                            tokens[j].range,
                            [](auto a, auto b)
                            {
                                return std::tie(a.begin, a.length)
                                       < std::tie(b.begin, b.length);
                            }
                        )
                    )
                    {
                        if (auto name = decode(source.copy(tokens[j].range)))
                        {
                            region_names.emplace(
                                *name,
                                std::pair{NameKind::Function, tokens[j].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::Identifier
                        && (tokens[j + 1].token == Token::Assign
                            || tokens[j + 1].token == Token::Semicolon
                            || tokens[j + 1].token == Token::LeftBrace)
                        && std::ranges::binary_search(
                            possible_declarations,
                            tokens[j].range,
                            [](auto a, auto b)
                            {
                                return std::tie(a.begin, a.length)
                                       < std::tie(b.begin, b.length);
                            }
                        )
                    )
                    {
                        if (auto name = decode(source.copy(tokens[j].range)))
                        {
                            region_names.emplace(
                                *name,
                                std::pair{NameKind::Variable, tokens[j].range}
                            );
                        }
                    }
                    if (tok == Token::Semicolon)
                    {
                        pending_nested_ns.clear();
                    }
                }
                else if (braces == 2 && !cur_nested_ns.empty())
                {
                    auto& nmap = nested_ns_names[cur_nested_ns];
                    auto  n    = j + 1;
                    if (tok == Token::KwEnum
                        && (tokens[n].token == Token::KwClass
                            || tokens[n].token == Token::KwStruct))
                    {
                        ++n;
                    }
                    if ((tok == Token::KwStruct || tok == Token::KwClass
                         || tok == Token::KwUnion || tok == Token::KwEnum)
                        && n + 1 < tokens.size()
                        && tokens[n].token == Token::Identifier
                        && (tokens[n + 1].token == Token::LeftBrace
                            || tokens[n + 1].token == Token::Colon
                            || tokens[n + 1].token == Token::Semicolon
                            || (tokens[n + 1].token == Token::Identifier
                                && source.copy(tokens[n + 1].range)
                                       == "final")))
                    {
                        if (auto name = decode(source.copy(tokens[n].range)))
                        {
                            nmap.emplace(
                                *name,
                                std::pair{NameKind::Type, tokens[n].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::KwUsing && j + 2 < tokens.size()
                        && tokens[j + 1].token == Token::Identifier
                        && tokens[j + 2].token == Token::Assign
                    )
                    {
                        if (auto name =
                                decode(source.copy(tokens[j + 1].range)))
                        {
                            nmap.emplace(
                                *name,
                                std::pair{NameKind::Type, tokens[j + 1].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::Identifier
                        && tokens[j + 1].token == Token::LeftParen
                        && std::ranges::binary_search(
                            possible_declarations,
                            tokens[j].range,
                            [](auto a, auto b)
                            {
                                return std::tie(a.begin, a.length)
                                       < std::tie(b.begin, b.length);
                            }
                        )
                    )
                    {
                        if (auto name = decode(source.copy(tokens[j].range)))
                        {
                            nmap.emplace(
                                *name,
                                std::pair{NameKind::Function, tokens[j].range}
                            );
                        }
                    }
                    else if (
                        tok == Token::Identifier
                        && (tokens[j + 1].token == Token::Assign
                            || tokens[j + 1].token == Token::Semicolon
                            || tokens[j + 1].token == Token::LeftBrace)
                        && std::ranges::binary_search(
                            possible_declarations,
                            tokens[j].range,
                            [](auto a, auto b)
                            {
                                return std::tie(a.begin, a.length)
                                       < std::tie(b.begin, b.length);
                            }
                        )
                    )
                    {
                        if (auto name = decode(source.copy(tokens[j].range)))
                        {
                            nmap.emplace(
                                *name,
                                std::pair{NameKind::Variable, tokens[j].range}
                            );
                        }
                    }
                }
            }
        }
        // Member names are visible throughout a complete class body (plain
        // class OR class template).
        std::string region_fn_template_name;
        if (prefix.starts_with("template")
            && it->forest->contains("function-definition") && tokens.size() >= 4
            && tokens[0].token == Token::KwTemplate
            && tokens[1].token == Token::Less)
        {
            std::size_t ad = 1, k = 2;
            for (; k < tokens.size() && ad > 0; ++k)
            {
                if (tokens[k].token == Token::Less)
                {
                    ++ad;
                }
                else if (tokens[k].token == Token::Greater)
                {
                    --ad;
                }
                else if (tokens[k].token == Token::ShiftRight)
                {
                    ad = ad >= 2 ? ad - 2 : 0;
                }
            }
            std::size_t pdep = 0, bdep = 0;
            for (; k + 1 < tokens.size(); ++k)
            {
                auto tk = tokens[k].token;
                if (tk == Token::LeftBrace)
                {
                    break;
                }
                if (tk == Token::LeftBracket)
                {
                    ++bdep;
                    continue;
                }
                if (tk == Token::RightBracket)
                {
                    if (bdep)
                    {
                        --bdep;
                    }
                    continue;
                }
                if (tk == Token::LeftParen)
                {
                    ++pdep;
                    continue;
                }
                if (tk == Token::RightParen)
                {
                    if (pdep)
                    {
                        --pdep;
                    }
                    continue;
                }
                if (!pdep && !bdep && tk == Token::Identifier
                    && tokens[k + 1].token == Token::LeftParen)
                {
                    if (auto nm = decode(source.copy(tokens[k].range)))
                    {
                        region_fn_template_name = *nm;
                    }
                    break;
                }
            }
        }
        std::set<std::string> class_method_names, class_field_names,
            class_type_names;
        std::map<std::string, TypeId> class_type_map;
        std::string                   region_class_name;
        auto                          any_class_body = class_body;
        if (any_class_body == tokens.end()
            && it->forest->contains("class-specifier"))
        {
            std::size_t adepth = 0;
            for (std::size_t j = 0; j + 2 < tokens.size(); ++j)
            {
                if (tokens[j].token == Token::KwTemplate
                    && j + 1 < tokens.size()
                    && tokens[j + 1].token == Token::Less)
                {
                    // Skip balanced `template<...>` head so `class T` inside
                    // template params is never mistaken for class-head!
                    std::size_t d = 1, k = j + 2;
                    for (; k < tokens.size() && d > 0; ++k)
                    {
                        if (tokens[k].token == Token::Less)
                        {
                            ++d;
                        }
                        else if (tokens[k].token == Token::Greater)
                        {
                            --d;
                        }
                        else if (tokens[k].token == Token::ShiftRight)
                        {
                            d = d >= 2 ? d - 2 : 0;
                        }
                    }
                    j = k > 0 ? k - 1 : j;
                    continue;
                }
                (void)adepth;
                if (tokens[j].token == Token::KwStruct
                    || tokens[j].token == Token::KwClass
                    || tokens[j].token == Token::KwUnion)
                {
                    if (j > 0 && tokens[j - 1].token == Token::KwEnum)
                    {
                        continue;
                    }
                    if (tokens[j + 1].token != Token::Identifier)
                    {
                        continue;
                    }
                    auto        nm = decode(source.copy(tokens[j + 1].range));
                    std::size_t k  = j + 2;
                    if (k < tokens.size() && tokens[k].token == Token::Less)
                    {
                        unsigned ad = 1;
                        ++k;
                        for (; k < tokens.size() && ad > 0; ++k)
                        {
                            if (tokens[k].token == Token::Less)
                            {
                                ++ad;
                            }
                            else if (tokens[k].token == Token::Greater)
                            {
                                --ad;
                            }
                            else if (tokens[k].token == Token::ShiftRight)
                            {
                                ad = ad >= 2 ? ad - 2 : 0;
                            }
                        }
                    }
                    while (k < tokens.size()
                           && tokens[k].token != Token::LeftBrace
                           && tokens[k].token != Token::Semicolon)
                    {
                        ++k;
                    }
                    if (k < tokens.size()
                        && tokens[k].token == Token::LeftBrace)
                    {
                        any_class_body = tokens.begin() + k;
                        if (nm)
                        {
                            region_class_name = *nm;
                        }
                        break;
                    }
                }
            }
        }
        else if (class_body != tokens.end())
        {
            if (auto nm = decode(source.copy(tokens[ClassName].range)))
            {
                region_class_name = *nm;
            }
        }
        if (!region_class_name.empty())
        {
            class_type_names.insert(region_class_name);
        }
        if (any_class_body != tokens.end())
        {
            auto        body_idx = std::size_t(any_class_body - tokens.begin());
            std::size_t colon_idx = body_idx;
            for (std::size_t bi = body_idx; bi > 0; --bi)
            {
                auto btk = tokens[bi - 1].token;
                if (btk == Token::Semicolon || btk == Token::LeftBrace
                    || btk == Token::RightBrace)
                {
                    break;
                }
                if (btk == Token::Colon)
                {
                    bool prev_sr =
                        bi >= 2 && tokens[bi - 2].token == Token::Colon;
                    bool next_sr =
                        bi < body_idx && tokens[bi].token == Token::Colon;
                    if (!prev_sr && !next_sr
                        && tokens[bi - 1].token == Token::Colon)
                    {
                        colon_idx = bi - 1;
                        break;
                    }
                }
            }
            if (colon_idx < body_idx)
            {
                std::set<std::string> body_ident_names;
                for (auto bjt = any_class_body; bjt != tokens.end(); ++bjt)
                {
                    if (bjt->token == Token::Identifier)
                    {
                        if (auto bnm = decode(source.copy(bjt->range)))
                        {
                            body_ident_names.insert(std::move(*bnm));
                        }
                    }
                }
                auto harvest_base = [&](TypeId base_t)
                {
                    try
                    {
                        (void)ensure_complete_record(base_t);
                    }
                    catch (...)
                    {}
                    if (!types_.record(base_t))
                    {
                        return;
                    }
                    auto visit_rec = [&](TypeId rt)
                    {
                        try
                        {
                            (void)ensure_complete_record(rt);
                        }
                        catch (...)
                        {}
                        auto* rr = types_.record(rt);
                        if (!rr)
                        {
                            return;
                        }
                        for (auto& fm : rr->members)
                        {
                            if (!fm.name.empty())
                            {
                                class_field_names.insert(fm.name);
                            }
                        }
                        auto ent = types_.get(types_.unqualify(rt)).entity;
                        if (auto mit = record_methods_.find(ent);
                            mit != record_methods_.end())
                        {
                            for (auto& mm : mit->second)
                            {
                                if (!mm.conversion && !mm.name.empty()
                                    && mm.name != region_class_name)
                                {
                                    class_method_names.insert(mm.name);
                                }
                            }
                        }
                        if (auto sit = nominal_scopes_.find(ent);
                            sit != nominal_scopes_.end())
                        {
                            auto msc = sit->second;
                            for (auto const& pnm : body_ident_names)
                            {
                                auto syms = scopes_.existing(msc, pnm);
                                if (syms.empty())
                                {
                                    continue;
                                }
                                auto kd = scopes_.get(syms.front()).kind;
                                if (kd == NameKind::Type)
                                {
                                    class_type_names.insert(pnm);
                                    if (scopes_.get(syms.front()).type)
                                    {
                                        class_type_map.try_emplace(
                                            pnm,
                                            scopes_.get(syms.front()).type
                                        );
                                    }
                                }
                                else if (kd == NameKind::Function)
                                {
                                    if (pnm != region_class_name)
                                    {
                                        class_method_names.insert(pnm);
                                    }
                                }
                                else if (
                                    kd == NameKind::Variable
                                    || kd == NameKind::Enumerator
                                )
                                {
                                    class_field_names.insert(pnm);
                                }
                            }
                        }
                    };
                    visit_rec(base_t);
                    try
                    {
                        walk_bases(
                            base_t,
                            [&](TypeId bt, std::span<std::uint32_t const>)
                            {
                                visit_rec(bt);
                            }
                        );
                    }
                    catch (...)
                    {}
                };
                unsigned                 adep = 0;
                std::vector<std::string> bchain;
                bool                     babs       = false;
                bool                     bhas_tmpl  = false;
                auto                     flush_base = [&]()
                {
                    if (!bhas_tmpl && !bchain.empty())
                    {
                        Lookup br;
                        try
                        {
                            auto lsc = simple_namespace_region ? evidence_scope
                                                               : f.scope;
                            auto pt  = start + 1;
                            br = (!babs && bchain.size() == 1)
                                     ? lookup(lsc, bchain.front(), pt)
                                     : qualified_lookup(lsc, bchain, pt, babs);
                        }
                        catch (...)
                        {}
                        if (br.status == Status::Valid && br.symbols.size() == 1
                            && scopes_.get(br.symbols.front()).kind
                                   == NameKind::Type)
                        {
                            harvest_base(scopes_.get(br.symbols.front()).type);
                        }
                    }
                    bchain.clear();
                    babs      = false;
                    bhas_tmpl = false;
                };
                for (std::size_t bi = colon_idx + 1; bi < body_idx; ++bi)
                {
                    auto btk = tokens[bi].token;
                    if (btk == Token::Less)
                    {
                        ++adep;
                        bhas_tmpl = true;
                        continue;
                    }
                    if (btk == Token::Greater)
                    {
                        if (adep)
                        {
                            --adep;
                        }
                        continue;
                    }
                    if (btk == Token::ShiftRight)
                    {
                        adep = adep >= 2 ? adep - 2 : 0;
                        continue;
                    }
                    if (adep != 0)
                    {
                        continue;
                    }
                    if (btk == Token::Comma)
                    {
                        flush_base();
                        continue;
                    }
                    if (btk == Token::KwPublic || btk == Token::KwProtected
                        || btk == Token::KwPrivate || btk == Token::KwVirtual)
                    {
                        continue;
                    }
                    if (btk == Token::ScopeResolution)
                    {
                        if (bchain.empty())
                        {
                            babs = true;
                        }
                        continue;
                    }
                    if (btk == Token::Identifier)
                    {
                        if (auto bnm = decode(source.copy(tokens[bi].range)))
                        {
                            bchain.push_back(*bnm);
                        }
                    }
                }
                flush_base();
            }
        }
        if (any_class_body != tokens.end())
        {
            unsigned          pdepth = 0;
            std::vector<bool> brace_is_class;
            bool              pending_class_kw = false;
            bool              after_assign = false, after_arrow = false,
                              after_requires = false, in_using = false;
            for (auto jt = any_class_body; jt != tokens.end(); ++jt)
            {
                auto tk = jt->token;
                if (tk == Token::LeftBrace)
                {
                    bool is_cls = (jt == any_class_body) || pending_class_kw;
                    pending_class_kw = false;
                    brace_is_class.push_back(is_cls);
                    if (is_cls)
                    {
                        after_assign   = false;
                        after_arrow    = false;
                        after_requires = false;
                        in_using       = false;
                    }
                    continue;
                }
                if (tk == Token::RightBrace)
                {
                    if (!brace_is_class.empty())
                    {
                        brace_is_class.pop_back();
                    }
                    if (brace_is_class.empty())
                    {
                        break;
                    }
                    if (brace_is_class.back())
                    {
                        after_assign     = false;
                        after_arrow      = false;
                        after_requires   = false;
                        in_using         = false;
                        pending_class_kw = false;
                    }
                    continue;
                }
                if (tk == Token::LeftParen)
                {
                    ++pdepth;
                    continue;
                }
                if (tk == Token::RightParen)
                {
                    if (pdepth)
                    {
                        --pdepth;
                    }
                    continue;
                }
                if (pdepth != 0)
                {
                    continue;
                }
                bool in_cls_body =
                    !brace_is_class.empty() && brace_is_class.back();
                if (in_cls_body)
                {
                    if (tk == Token::Semicolon)
                    {
                        after_assign     = false;
                        after_arrow      = false;
                        after_requires   = false;
                        in_using         = false;
                        pending_class_kw = false;
                        continue;
                    }
                    if (tk == Token::Colon || tk == Token::Comma)
                    {
                        after_assign = false;
                        continue;
                    }
                    if (tk == Token::Assign)
                    {
                        after_assign     = true;
                        pending_class_kw = false;
                        continue;
                    }
                    if (tk == Token::Arrow)
                    {
                        after_arrow = true;
                        continue;
                    }
                    if (tk == Token::KwRequires)
                    {
                        after_requires = true;
                        continue;
                    }
                }
                // Member alias: `using Alias = ...;` (at any nested class
                // depth)
                if (tk == Token::KwUsing && std::next(jt) != tokens.end()
                    && std::next(jt)->token == Token::Identifier
                    && std::next(jt, 2) != tokens.end()
                    && std::next(jt, 2)->token == Token::Assign)
                {
                    if (in_cls_body)
                    {
                        in_using = true;
                    }
                    bool is_tpl_alias =
                        (jt != any_class_body
                         && (std::prev(jt)->token == Token::Greater
                             || std::prev(jt)->token == Token::ShiftRight));
                    if (auto nm = decode(source.copy(std::next(jt)->range)))
                    {
                        class_type_names.insert(*nm);
                        if (is_tpl_alias)
                        {
                            local_alias_templates.try_emplace(
                                *nm,
                                std::next(jt)->range.end()
                            );
                        }
                    }
                }
                // Nested struct/class/union/enum (at any nested class depth,
                // e.g.
                // `iocp_thread_pool::scheduler::schedule_sender::op_state`)
                else if (
                    (tk == Token::KwStruct || tk == Token::KwClass
                     || tk == Token::KwUnion || tk == Token::KwEnum)
                    && std::next(jt) != tokens.end()
                )
                {
                    auto nt = std::next(jt);
                    if (tk == Token::KwEnum
                        && (nt->token == Token::KwClass
                            || nt->token == Token::KwStruct)
                        && std::next(nt) != tokens.end())
                    {
                        ++nt;
                        jt = std::prev(nt);
                    }
                    else if (in_cls_body && tk != Token::KwEnum)
                    {
                        auto pk = jt != any_class_body ? std::prev(jt)->token
                                                       : Token::Invalid;
                        if (pk != Token::Less && pk != Token::Comma
                            && nt->token == Token::Identifier
                            && std::next(nt) != tokens.end()
                            && (std::next(nt)->token == Token::LeftBrace
                                || std::next(nt)->token == Token::Colon
                                || (std::next(nt)->token == Token::Identifier
                                    && source.copy(std::next(nt)->range)
                                           == "final")))
                        {
                            pending_class_kw = true;
                        }
                    }
                    if (nt->token == Token::Identifier
                        && std::next(nt) != tokens.end()
                        && (std::next(nt)->token == Token::LeftBrace
                            || std::next(nt)->token == Token::Colon
                            || std::next(nt)->token == Token::Semicolon
                            || (std::next(nt)->token == Token::Identifier
                                && source.copy(std::next(nt)->range)
                                       == "final")))
                    {
                        if (auto nm = decode(source.copy(nt->range)))
                        {
                            class_type_names.insert(*nm);
                        }
                    }
                }
                // Member function or data member name at any class body depth
                else if (
                    in_cls_body && tk == Token::Identifier
                    && std::next(jt) != tokens.end()
                )
                {
                    auto nxt = std::next(jt)->token;
                    auto ptk = jt != any_class_body ? std::prev(jt)->token
                                                    : Token::Invalid;
                    std::string psp = jt != any_class_body
                                          ? source.copy(std::prev(jt)->range)
                                          : std::string{};
                    if (nxt == Token::LeftParen)
                    {
                        bool is_conv_op =
                            (jt != tokens.begin()
                             && std::prev(jt)->token == Token::KwOperator);
                        if (!is_conv_op && !in_using && !after_assign
                            && !after_arrow && ptk != Token::ScopeResolution
                            && ptk != Token::Arrow && ptk != Token::Less
                            && ptk != Token::Assign && ptk != Token::Comma
                            && psp != "." && psp != "~")
                        {
                            if (auto nm = decode(source.copy(jt->range));
                                nm && *nm != region_class_name
                                && !class_type_names.contains(*nm))
                            {
                                class_method_names.insert(*nm);
                            }
                        }
                    }
                    else if (
                        nxt == Token::Semicolon || nxt == Token::Assign
                        || nxt == Token::LeftBrace || nxt == Token::LeftBracket
                    )
                    {
                        if (!in_using && !after_assign && !after_arrow
                            && !after_requires && jt != any_class_body
                            && ptk != Token::KwUsing && ptk != Token::KwStruct
                            && ptk != Token::KwClass && ptk != Token::KwUnion
                            && ptk != Token::KwEnum && ptk != Token::Assign
                            && ptk != Token::Arrow && ptk != Token::RightParen
                            && ptk != Token::ScopeResolution
                            && ptk != Token::Colon && ptk != Token::Comma
                            && ptk != Token::KwPublic
                            && ptk != Token::KwProtected
                            && ptk != Token::KwPrivate)
                        {
                            if (auto nm = decode(source.copy(jt->range));
                                nm && !class_type_names.contains(*nm))
                            {
                                class_field_names.insert(*nm);
                            }
                        }
                    }
                }
            }
        }
        std::map<ast::ByteOffset, unsigned> class_braces;
        if (plain_class_region)
        {
            unsigned braces = 0, parens = 0;
            for (std::size_t j = 0; j < tokens.size(); ++j)
            {
                auto& t                     = tokens[j];
                class_braces[t.range.begin] = braces;
                if (braces == 1 && !parens && j + 1 < tokens.size()
                    && t.token == Token::Identifier
                    && tokens[j + 1].token == Token::LeftParen
                    && t.range != tokens[ClassName].range
                    && std::ranges::binary_search(
                        possible_declarations,
                        t.range,
                        [](auto a, auto b)
                        {
                            return std::tie(a.begin, a.length)
                                   < std::tie(b.begin, b.length);
                        }
                    ))
                {
                    if (auto n = decode(source.copy(t.range));
                        n && *n != source.copy(tokens[ClassName].range))
                    {
                        class_method_names.insert(*n);
                    }
                }
                if (t.token == Token::LeftBrace)
                {
                    ++braces;
                }
                else if (t.token == Token::RightBrace && braces)
                {
                    --braces;
                }
                else if (t.token == Token::LeftParen)
                {
                    ++parens;
                }
                else if (t.token == Token::RightParen && parens)
                {
                    --parens;
                }
            }
        }
        // Region-local type binding for a simple template declaration in
        // a chain of namespace definitions. Prove the complete enclosing
        // shape before supplying any facts; actual declarations remain
        // exclusively the responsibility of analyze_declaration.
        std::map<ast::ByteOffset, NameKind> namespace_template_facts;
        if (tokens.size() >= 12)
        {
            auto     q          = tokens.begin();
            unsigned namespaces = 0;
            while (tokens.end() - q >= 3 && q->token == Token::KwNamespace
                   && std::next(q)->token == Token::Identifier
                   && std::next(q, 2)->token == Token::LeftBrace)
            {
                ++namespaces;
                q += 3;
            }
            auto end   = tokens.end();
            bool shape = namespaces > 0 && end - q >= 6;
            for (unsigned i = 0; shape && i < namespaces; ++i)
            {
                if (end == q || std::prev(end)->token != Token::RightBrace)
                {
                    shape = false;
                }
                else
                {
                    --end;
                }
            }
            if (shape && end - q >= 6 && q->token == Token::KwTemplate
                && std::next(q)->token == Token::Less
                && (std::next(q, 2)->token == Token::KwClass
                    || std::next(q, 2)->token == Token::KwTypename)
                && std::next(q, 3)->token == Token::Identifier
                && std::next(q, 4)->token == Token::Greater)
            {
                auto param = decode(source.copy(std::next(q, 3)->range));
                q += 5;
                if (param && end - q >= 4 && q->token == Token::KwUsing
                    && std::next(q)->token == Token::Identifier
                    && std::next(q, 2)->token == Token::Assign)
                {
                    auto name = decode(source.copy(std::next(q)->range));
                    q += 3;
                    shape = name && *name != *param && q != end
                            && q->token == Token::Identifier
                            && source.copy(q->range) == *param;
                    if (shape)
                    {
                        namespace_template_facts.emplace(
                            q->range.begin,
                            NameKind::Type
                        );
                        ++q;
                        while (q != end
                               && (q->token == Token::Star
                                   || source.copy(q->range) == "&"
                                   || source.copy(q->range) == "&&"
                                   || q->token == Token::KwConst
                                   || q->token == Token::KwVolatile))
                        {
                            ++q;
                        }
                        shape = end - q == 1 && q->token == Token::Semicolon;
                    }
                }
                else if (
                    param && end - q >= 5
                    && (q->token == Token::KwClass
                        || q->token == Token::KwStruct
                        || q->token == Token::KwUnion)
                    && std::next(q)->token == Token::Identifier
                    && std::next(q, 2)->token == Token::LeftBrace
                )
                {
                    auto name = decode(source.copy(std::next(q)->range));
                    shape     = name && *param != *name;
                    q += 3;
                    while (shape && q != end && q->token != Token::RightBrace)
                    {
                        if (end - q < 3
                            || std::next(q)->token != Token::Identifier
                            || std::next(q, 2)->token != Token::Semicolon)
                        {
                            shape = false;
                            break;
                        }
                        auto field = decode(source.copy(std::next(q)->range));
                        if (!field || *field == *param || *field == *name)
                        {
                            shape = false;
                            break;
                        }
                        if (q->token == Token::Identifier
                            && source.copy(q->range) == *param)
                        {
                            namespace_template_facts.emplace(
                                q->range.begin,
                                NameKind::Type
                            );
                        }
                        else if (
                            q->token != Token::KwInt
                            && q->token != Token::KwBool
                            && q->token != Token::KwChar
                            && q->token != Token::KwFloat
                            && q->token != Token::KwDouble
                        )
                        {
                            shape = false;
                            break;
                        }
                        q += 3;
                    }
                    if (shape && end - q >= 2 && q->token == Token::RightBrace
                        && std::next(q)->token == Token::Semicolon)
                    {
                        q += 2;
                        while (shape && q != end)
                        {
                            if (end - q < 6 || q->token != Token::KwTemplate
                                || (std::next(q)->token != Token::KwClass
                                    && std::next(q)->token != Token::KwStruct
                                    && std::next(q)->token != Token::KwUnion)
                                || std::next(q, 2)->token != Token::Identifier
                                || source.copy(std::next(q, 2)->range) != *name
                                || std::next(q, 3)->token != Token::Less)
                            {
                                shape = false;
                                break;
                            }
                            namespace_template_facts.emplace(
                                std::next(q, 2)->range.begin,
                                NameKind::Template
                            );
                            q += 4;
                            while (q != end && q->token != Token::Semicolon
                                   && q->token != Token::LeftBrace
                                   && q->token != Token::RightBrace)
                            {
                                ++q;
                            }
                            if (q == end || q->token != Token::Semicolon
                                || std::prev(q)->token != Token::Greater)
                            {
                                shape = false;
                                break;
                            }
                            ++q;
                        }
                    }
                    else
                    {
                        shape = false;
                    }
                }
                else
                {
                    shape = false;
                }
            }
            else
            {
                shape = false;
            }
            if (!shape)
            {
                namespace_template_facts.clear();
            }
        }
        // A concrete guide has a namespace-scope class-template name followed
        // by a parameter list and a trailing simple-template-id. No type-less
        // ordinary function declaration can have this shape. Only classify
        // established names.
        bool guide_region = false;
        if (it->forest->contains("deduction-guide")
            && tokens.size() > top_off + 6
            && tokens.back().token == Token::Semicolon)
        {
            auto g_it = tokens.begin() + top_off;
            if (g_it->token == Token::KwTemplate
                && std::next(g_it) != tokens.end()
                && std::next(g_it)->token == Token::Less)
            {
                g_it += 2;
                int ad = 1;
                while (g_it != tokens.end() && ad > 0)
                {
                    if (g_it->token == Token::Less)
                    {
                        ++ad;
                    }
                    else if (g_it->token == Token::Greater)
                    {
                        --ad;
                    }
                    else if (g_it->token == Token::ShiftRight)
                    {
                        ad = ad >= 2 ? ad - 2 : 0;
                    }
                    ++g_it;
                }
            }
            if (g_it != tokens.end() && g_it->token == Token::KwExplicit)
            {
                ++g_it;
                if (g_it != tokens.end() && g_it->token == Token::LeftParen)
                {
                    ++g_it;
                    int pd = 1;
                    while (g_it != tokens.end() && pd > 0)
                    {
                        if (g_it->token == Token::LeftParen)
                        {
                            ++pd;
                        }
                        else if (g_it->token == Token::RightParen)
                        {
                            --pd;
                        }
                        ++g_it;
                    }
                }
            }
            if (tokens.end() - g_it >= 7 && g_it->token == Token::Identifier
                && std::next(g_it)->token == Token::LeftParen)
            {
                auto head = decode(source.copy(g_it->range));
                auto found =
                    head ? lookup(f.scope, *head, start + 1) : Lookup{};
                auto rp = std::next(g_it, 2);
                int  pd = 1;
                while (rp != tokens.end() && pd > 0)
                {
                    if (rp->token == Token::LeftParen)
                    {
                        ++pd;
                    }
                    else if (rp->token == Token::RightParen)
                    {
                        --pd;
                    }
                    if (pd > 0)
                    {
                        ++rp;
                    }
                }
                if (pd == 0 && rp != tokens.end()
                    && std::next(rp) != tokens.end()
                    && std::next(rp)->token == Token::Arrow)
                {
                    auto arrow     = std::next(rp);
                    bool has_brace = std::ranges::any_of(
                        std::ranges::subrange(g_it, tokens.end()),
                        [](auto& t)
                        {
                            return t.token == Token::LeftBrace;
                        }
                    );
                    if (!has_brace && found.status == Status::Valid
                        && found.symbols.size() == 1
                        && (record_templates_.contains(found.symbols.front())
                            || ast_class_templates_.contains(
                                found.symbols.front()
                            ))
                        && tokens.end() - arrow >= 5
                        && std::next(arrow)->token == Token::Identifier
                        && std::next(arrow, 2)->token == Token::Less)
                    {
                        guide_region = true;
                    }
                }
            }
        }
        auto is_enclosing_self_call =
            [&](std::span<std::string const> chain_span, bool is_abs) -> bool
        {
            if (region_fn_template_name.empty() || chain_span.size() < 2
                || chain_span.back() != region_fn_template_name)
            {
                return false;
            }
            auto pref = qualified_lookup(
                f.scope,
                chain_span.first(chain_span.size() - 1),
                start + 1,
                is_abs
            );
            if (pref.status != Status::Valid || pref.symbols.size() != 1)
            {
                return false;
            }
            auto ms = scopes_.get(pref.symbols.front()).member_scope;
            if (!ms)
            {
                return false;
            }
            for (auto sc = f.scope; sc; sc = scopes_.parent(sc))
            {
                if (sc == ms)
                {
                    return true;
                }
            }
            return false;
        };
        std::vector<pg::Evidence> facts;
        bool                      any = false;
        for (auto c : it->forest->conditions())
        {
            auto text     = source.copy(c.range);
            auto before   = c.range.begin >= start
                                ? trim(
                                      std::string_view(prefix).substr(
                                          0,
                                          std::size_t(c.range.begin - start)
                                      )
                                  )
                                : std::string_view{};
            auto kind     = c.kind;
            auto evidence = pg::Evidence::Unknown;
            auto pos      = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                c.range.begin,
                [](auto& t, auto v)
                {
                    return t.range.begin < v;
                }
            );
            // The first qualifier has a ScopeName predicate spanning the ::.
            auto ident               = std::string_view(text);
            bool indexed_template_id = false;
            if (kind == cfg::Predicate::TypeName
                || kind == cfg::Predicate::TemplateName
                || kind == cfg::Predicate::TypeTemplateName)
            {
                auto ellipsis = ident.find("...");
                if (ellipsis != std::string_view::npos)
                {
                    auto base = trim(ident.substr(0, ellipsis));
                    if ((template_parameters.contains(std::string(base))
                         || tt_names.contains(std::string(base)))
                        && trim(ident.substr(ellipsis + 3)).starts_with("["))
                    {
                        auto close = ident.rfind(']');
                        auto nxt   = std::lower_bound(
                            tokens.begin(),
                            tokens.end(),
                            c.range.end(),
                            [](auto& t, auto b)
                            {
                                return t.range.begin < b;
                            }
                        );
                        if (close != std::string_view::npos
                            && (trim(ident.substr(close + 1)).starts_with("<")
                                || (nxt != tokens.end()
                                    && nxt->token == Token::Less)))
                        {
                            indexed_template_id = true;
                        }
                        ident = base;
                    }
                }
            }
            if (kind == cfg::Predicate::ScopeName && ident.ends_with("::"))
            {
                ident = trim(ident.substr(0, ident.size() - 2));
            }
            bool template_id = indexed_template_id;
            if (auto lt = ident.find('<'); lt != std::string_view::npos)
            {
                template_id = true;
                ident       = trim(ident.substr(0, lt));
            }
            // A grammar predicate can cover a whole qualified name
            // (e.g. template-name N::f), not only its final identifier.
            std::vector<std::string> chain;
            bool                     absolute = ident.starts_with("::");
            if (absolute)
            {
                ident = trim(ident.substr(2));
            }
            for (auto part = ident; !part.empty();)
            {
                auto sep = part.find("::");
                auto d   = decode(trim(part.substr(0, sep)));
                if (!d)
                {
                    chain.clear();
                    break;
                }
                chain.push_back(std::move(*d));
                if (sep == std::string_view::npos)
                {
                    break;
                }
                part = trim(part.substr(sep + 2));
                if (part.empty())
                {
                    chain.clear();
                    break;
                }
            }
            if (!chain.empty())
            {
                auto     decoded = chain.back();
                NameKind name    = NameKind::Variable;
                bool     named = false, has_scope = false,
                         variable_template_name = false;
                std::ranges::reverse(chain);
                auto q = pos;
                while (!absolute && q != tokens.begin())
                {
                    auto colon = std::prev(q);
                    if (colon->token != Token::ScopeResolution)
                    {
                        break;
                    }
                    if (colon == tokens.begin())
                    {
                        absolute = true;
                        q        = colon;
                        break;
                    }
                    auto prev = std::prev(colon);
                    if (prev->token != Token::Identifier)
                    {
                        if (prev->token == Token::Greater
                            || prev->token == Token::RightParen
                            || prev->token == Token::RightBracket)
                        {
                            chain.clear();
                            break;
                        }
                        absolute = true;
                        q        = colon;
                        break;
                    }
                    auto spelling = source.copy(prev->range);
                    auto d        = decode(spelling);
                    if (!d)
                    {
                        chain.clear();
                        break;
                    }
                    chain.push_back(*d);
                    q = prev;
                }
                std::ranges::reverse(chain);
                auto lead = q == tokens.end() ? c.range.begin : q->range.begin;
                auto lead_prefix = lead >= start
                                       ? trim(
                                             std::string_view(prefix).substr(
                                                 0,
                                                 std::size_t(lead - start)
                                             )
                                         )
                                       : std::string_view{};
                // Only top-level prefix type names, a declaration-free
                // static_assert expression, or a simple namespace alias.
                bool safe = lead_prefix.empty() || lead_prefix == "export"
                            || lead_prefix == "inline"
                            || lead_prefix == "export inline" || guide_region;
                bool static_assert_context =
                    trim(prefix).starts_with("static_assert")
                    && !it->forest->contains("lambda-expression")
                    && !it->forest->contains("requires-expression")
                    && std::ranges::none_of(
                        tokens,
                        [&](auto& t)
                        {
                            return t.token == Token::KwRequires
                                   || t.token == Token::KwTemplate
                                   || t.token == Token::KwClass
                                   || t.token == Token::KwStruct
                                   || t.token == Token::KwUnion
                                   || t.token == Token::KwEnum
                                   || t.token == Token::KwUsing
                                   || t.token == Token::KwTypedef;
                        }
                    );
                // An explicit template splice does not introduce a scope. The
                // surrounding static_assert can use established type names.
                if (!static_assert_context
                    && trim(prefix).starts_with("static_assert")
                    && !it->forest->contains("lambda-expression")
                    && !it->forest->contains("requires-expression"))
                {
                    bool splice = false, clean = true;
                    for (auto jt = tokens.begin(); jt != tokens.end(); ++jt)
                    {
                        auto t = jt->token;
                        if (t == Token::KwTemplate)
                        {
                            if (std::next(jt) == tokens.end()
                                || std::next(jt)->token != Token::SpliceBegin)
                            {
                                clean = false;
                                break;
                            }
                            splice = true;
                        }
                        else if (
                            t == Token::KwRequires || t == Token::KwClass
                            || t == Token::KwStruct || t == Token::KwUnion
                            || t == Token::KwEnum || t == Token::KwUsing
                            || t == Token::KwTypedef || t == Token::LeftBrace
                            || t == Token::RightBrace
                        )
                        {
                            clean = false;
                            break;
                        }
                    }
                    static_assert_context = splice && clean;
                }
                bool namespace_alias_context =
                    prefix.starts_with("namespace ")
                    && before.find('=') != std::string_view::npos
                    && before.find('{') == std::string_view::npos;
                bool type_alias_context =
                    prefix.starts_with("using ")
                    && before.find('=') != std::string_view::npos
                    && before.find('{') == std::string_view::npos;
                bool using_context =
                    prefix.starts_with("using ")
                    && before.find('{') == std::string_view::npos;
                if (static_assert_context || namespace_alias_context
                    || type_alias_context || using_context)
                {
                    safe = true;
                }
                // A top-level constexpr auto reflection initializer has no
                // intervening scope or other declarator. Its own declared
                // name is already visible, so never infer a binding for it.
                if (!safe && tokens.size() >= 7
                    && tokens[0].token == Token::KwConstexpr
                    && tokens[1].token == Token::KwAuto
                    && tokens[2].token == Token::Identifier
                    && tokens[3].token == Token::Assign
                    && tokens[4].token == Token::Reflect
                    && tokens.back().token == Token::Semicolon
                    && q >= tokens.begin() + 5 && q != tokens.end())
                {
                    auto first = tokens.begin() + 5;
                    bool abs   = first->token == Token::ScopeResolution;
                    if (abs)
                    {
                        ++first;
                    }
                    bool shape = first != std::prev(tokens.end());
                    for (auto jt = first; jt != std::prev(tokens.end()); ++jt)
                    {
                        if (jt->token
                            != ((jt - first) % 2 ? Token::ScopeResolution
                                                 : Token::Identifier))
                        {
                            shape = false;
                            break;
                        }
                    }
                    if (shape
                        && std::prev(tokens.end(), 2)->token
                               == Token::Identifier
                        && (abs
                            || source.copy(first->range)
                                   != source.copy(tokens[2].range)))
                    {
                        safe = true;
                    }
                }

                if (!safe && tokens.size() >= 7
                    && tokens[0].token == Token::KwConstexpr
                    && tokens[1].token == Token::KwAuto
                    && tokens[2].token == Token::Identifier
                    && tokens[3].token == Token::Assign
                    && tokens.back().token == Token::Semicolon
                    && q >= tokens.begin() + 4 && q != tokens.end())
                {
                    bool     shape  = true;
                    unsigned parens = 0;
                    for (auto jt = tokens.begin() + 4;
                         jt != std::prev(tokens.end());
                         ++jt)
                    {
                        auto t = jt->token;
                        if (t == Token::LeftParen)
                        {
                            ++parens;
                        }
                        else if (t == Token::RightParen)
                        {
                            if (!parens)
                            {
                                shape = false;
                                break;
                            }
                            --parens;
                        }
                        else if (
                            t == Token::LeftBrace || t == Token::RightBrace
                            || t == Token::LeftBracket
                            || t == Token::RightBracket || t == Token::Semicolon
                            || t == Token::KwTemplate || t == Token::KwClass
                            || t == Token::KwStruct || t == Token::KwUnion
                            || t == Token::KwEnum || t == Token::KwRequires
                            || (t == Token::Comma && !parens)
                        )
                        {
                            shape = false;
                            break;
                        }
                    }
                    if (shape && !parens
                        && source.copy(q->range)
                               != source.copy(tokens[2].range))
                    {
                        safe = true;
                    }
                }
                // An isolated scalar constexpr initializer consisting of a
                // qualified enumerator (possibly wrapped in an explicit int
                // conversion) introduces no new scope. The declarator's own
                // name must still shadow outer names.
                if (!safe && tokens.size() >= 8
                    && tokens[0].token == Token::KwConstexpr
                    && tokens[1].token == Token::KwInt
                    && tokens[2].token == Token::Identifier
                    && tokens[3].token == Token::Assign
                    && tokens.back().token == Token::Semicolon
                    && q != tokens.end())
                {
                    auto first = tokens.begin() + 4,
                         last  = std::prev(tokens.end());
                    if (last - first >= 6 && first->token == Token::KwInt
                        && ((std::next(first)->token == Token::LeftBrace
                             && std::prev(last)->token == Token::RightBrace)
                            || (std::next(first)->token == Token::LeftParen
                                && std::prev(last)->token
                                       == Token::RightParen)))
                    {
                        first += 2;
                        --last;
                    }
                    auto head = first;
                    bool abs =
                        head != last && head->token == Token::ScopeResolution;
                    if (abs)
                    {
                        ++head;
                    }
                    bool shape = last - head >= 3 && (last - head) % 2 == 1
                                 && q >= first && q < last;
                    for (auto jt = head; shape && jt != last; ++jt)
                    {
                        if (jt->token
                            != ((jt - head) % 2 ? Token::ScopeResolution
                                                : Token::Identifier))
                        {
                            shape = false;
                        }
                    }
                    if (shape
                        && (abs
                            || source.copy(head->range)
                                   != source.copy(tokens[2].range)))
                    {
                        safe = true;
                    }
                }
                if (q != tokens.end() && q - tokens.begin() >= 2
                    && std::prev(q)->token == Token::KwNamespace
                    && std::prev(q, 2)->token == Token::KwUsing
                    && (kind == cfg::Predicate::NamespaceName
                        || kind == cfg::Predicate::ScopeName))
                {
                    bool shadow = false;
                    for (auto jt = tokens.begin(); jt != std::prev(q, 2); ++jt)
                    {
                        if (jt->token == Token::Identifier)
                        {
                            auto earlier = decode(source.copy(jt->range));
                            if (earlier
                                && std::ranges::find(chain, *earlier)
                                       != chain.end())
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        safe = true;
                    }
                }
                if (!absolute && chain.size() == 1 && !template_id
                    && kind == cfg::Predicate::NamespaceName
                    && q != tokens.end() && q - tokens.begin() >= 2
                    && std::prev(q)->token == Token::KwNamespace
                    && std::prev(q, 2)->token == Token::KwUsing
                    && tokens.size() > 3
                    && tokens[0].token == Token::KwNamespace
                    && tokens[1].token == Token::Identifier
                    && tokens[2].token == Token::LeftBrace)
                {
                    unsigned depth = 0;
                    bool     known = false, shadow = false;
                    for (auto jt = tokens.begin(); jt != q; ++jt)
                    {
                        if (jt->token == Token::LeftBrace)
                        {
                            ++depth;
                        }
                        else if (jt->token == Token::RightBrace && depth)
                        {
                            --depth;
                        }
                        else if (jt->token == Token::Identifier)
                        {
                            auto earlier = decode(source.copy(jt->range));
                            if (earlier && *earlier == decoded)
                            {
                                if (depth == 1 && jt != tokens.begin()
                                    && std::prev(jt)->token
                                           == Token::KwNamespace
                                    && std::next(jt) != q
                                    && std::next(jt)->token == Token::LeftBrace
                                    && !known)
                                {
                                    known = true;
                                }
                                else
                                {
                                    shadow = true;
                                }
                            }
                        }
                    }
                    if (known && !shadow && (depth == 1 || depth == 2))
                    {
                        name      = NameKind::Namespace;
                        named     = true;
                        has_scope = true;
                    }
                }
                if (!safe && !lead_prefix.empty())
                {
                    safe = std::ranges::all_of(
                        std::ranges::subrange(tokens.begin(), q),
                        [](auto& t)
                        {
                            switch (t.token)
                            {
                                case Token::KwConst:
                                case Token::KwVolatile:
                                case Token::KwConstexpr:
                                case Token::KwConstinit:
                                case Token::KwExtern:
                                case Token::KwStatic:
                                case Token::KwTypedef:
                                case Token::KwTypename:
                                    return true;
                                default:
                                    return false;
                            }
                        }
                    );
                }
                bool plain_concept = concept_region;
                if (plain_concept && before.find('=') != std::string_view::npos)
                {
                    bool shadow = false;
                    if (auto hits = potential_names.find(decoded);
                        hits != potential_names.end())
                    {
                        for (auto r : hits->second)
                        {
                            if (r.begin < c.range.begin)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        safe = true;
                    }
                }
                bool plain_function_template =
                    prefix.starts_with("template")
                    && (it->forest->contains("function-definition")
                        || (it->forest->contains("init-declarator")
                            && it->forest->contains("parameters-and-qualifiers")
                            && !tokens.empty()
                            && tokens.back().token == Token::Semicolon))
                    && std::size_t(
                           std::ranges::count_if(
                               tokens,
                               [](auto& t)
                               {
                                   return t.token == Token::KwTemplate;
                               }
                           )
                       )
                           == 1 + concept_tt_names.size()
                                  + variable_tt_names.size()
                    && !it->forest->contains("class-specifier")
                    && !it->forest->contains("lambda-expression");
                bool plain_class_template =
                    it->forest->contains("class-specifier")
                    && !it->forest->contains("base-clause")
                    && std::ranges::count_if(
                           tokens,
                           [](auto& t)
                           {
                               return t.token == Token::KwTemplate;
                           }
                       ) == 1;
                bool plain_deduction_guide =
                    prefix.starts_with("template")
                    && it->forest->contains("deduction-guide")
                    && !it->forest->contains("function-definition")
                    && !it->forest->contains("class-specifier")
                    && !it->forest->contains("lambda-expression")
                    && std::size_t(
                           std::ranges::count_if(
                               tokens,
                               [](auto& t)
                               {
                                   return t.token == Token::KwTemplate;
                               }
                           )
                       )
                           == 1 + concept_tt_names.size()
                                  + variable_tt_names.size();
                // A plain class's injected-class-name is a type before
                // its member list is materialized. Only classify its first
                // unqualified use in the outer member context: subsequent
                // uses may have been hidden by declarations in the body.
                bool injected = false;
                if (!template_id && !absolute && chain.size() == 1
                    && tokens.size() >= 4 && q != tokens.end()
                    && q >= tokens.begin() + 3
                    && (tokens[0].token == Token::KwClass
                        || tokens[0].token == Token::KwStruct
                        || tokens[0].token == Token::KwUnion)
                    && tokens[1].token == Token::Identifier
                    && tokens[2].token == Token::LeftBrace)
                {
                    auto head_name = decode(source.copy(tokens[1].range));
                    injected       = head_name && *head_name == decoded;
                    for (auto jt = tokens.begin() + 3; injected && jt != q;
                         ++jt)
                    {
                        if (jt->token == Token::LeftBrace
                            || jt->token == Token::RightBrace
                            || jt->token == Token::KwTemplate)
                        {
                            injected = false;
                            break;
                        }
                        if (jt->token == Token::Identifier)
                        {
                            auto previous = decode(source.copy(jt->range));
                            if (previous && *previous == decoded)
                            {
                                injected = false;
                            }
                        }
                    }
                }
                if (!template_id && !absolute && chain.size() == 1
                    && q != tokens.end() && q >= tokens.begin() + 3
                    && std::next(q) != tokens.end()
                    && (tokens[0].token == Token::KwClass
                        || tokens[0].token == Token::KwStruct)
                    && tokens[1].token == Token::Identifier
                    && tokens[2].token == Token::LeftBrace
                    && source.copy(q->range) == source.copy(tokens[1].range)
                    && (source.copy(std::next(q)->range) == "&"
                        || source.copy(std::next(q)->range) == "&&"))
                {
                    auto prior = std::prev(q);
                    if (prior->token == Token::KwConst)
                    {
                        prior = std::prev(prior);
                    }
                    bool explicit_this = prior->token == Token::KwThis;
                    if (explicit_this)
                    {
                        prior = std::prev(prior);
                    }
                    bool param_pos =
                        prior->token == Token::Comma
                        || (prior->token == Token::LeftParen
                            && prior != tokens.begin()
                            && std::prev(prior)->token == Token::Identifier
                            && (explicit_this
                                || source.copy(std::prev(prior)->range)
                                       == source.copy(tokens[1].range)
                                || std::ranges::any_of(
                                    std::ranges::subrange(
                                        tokens.begin(),
                                        prior
                                    ),
                                    [](auto& t)
                                    {
                                        return t.token == Token::KwFriend;
                                    }
                                )));
                    if (param_pos)
                    {
                        std::size_t braces = 0;
                        for (auto jt = tokens.begin(); jt != q; ++jt)
                        {
                            if (jt->token == Token::LeftBrace)
                            {
                                ++braces;
                            }
                            else if (jt->token == Token::RightBrace && braces)
                            {
                                --braces;
                            }
                        }
                        if (braces == 1)
                        {
                            injected = true;
                        }
                    }
                }
                bool has_non_expansion_template = false;
                for (std::size_t ti = 0; ti < tokens.size(); ++ti)
                {
                    if (tokens[ti].token == Token::KwTemplate
                        && (ti + 1 >= tokens.size()
                            || tokens[ti + 1].token != Token::KwFor))
                    {
                        has_non_expansion_template = true;
                        break;
                    }
                }
                bool simple_function =
                    it->forest->contains("function-definition")
                    && !it->forest->contains("class-specifier")
                    && !it->forest->contains("lambda-expression")
                    && !it->forest->contains("requires-expression")
                    && !has_non_expansion_template
                    && std::ranges::none_of(
                        tokens,
                        [&](auto& t)
                        {
                            return t.token == Token::KwUsing
                                   || t.token == Token::KwNamespace
                                   || t.token == Token::KwEnum
                                   || t.token == Token::KwTypedef;
                        }
                    );
                bool local_array_name = false, own_function_name = false;
                if (!template_id && chain.size() == 1 && !absolute
                    && q != tokens.end()
                    && std::distance(tokens.begin(), q) >= 2
                    && std::prev(q)->token == Token::Less)
                {
                    auto outer = std::prev(q, 2);
                    if (outer->token == Token::Identifier
                        && std::ranges::all_of(
                            std::ranges::subrange(tokens.begin(), outer),
                            [](auto& t)
                            {
                                return t.token == Token::KwConst
                                       || t.token == Token::KwVolatile
                                       || t.token == Token::KwConstexpr;
                            }
                        ))
                    {
                        auto name_ = decode(source.copy(outer->range));
                        if (name_)
                        {
                            auto found = lookup(f.scope, *name_, start);
                            if (found.status == Status::Valid
                                && found.symbols.size() == 1
                                && (template_ids_.contains(
                                        found.symbols.front()
                                    )
                                    || ast_class_templates_.contains(
                                        found.symbols.front()
                                    )
                                    || ast_alias_templates_.contains(
                                        found.symbols.front()
                                    ))
                                && !function_templates_.contains(
                                    found.symbols.front()
                                )
                                && !ast_function_templates_.contains(
                                    found.symbols.front()
                                ))
                            {
                                safe = true;
                            }
                        }
                    }
                }
                if (prefix.starts_with("template")
                    && before.find('{') == std::string_view::npos
                    && (it->forest->contains("class-specifier")
                        || it->forest->contains("explicit-instantiation"))
                    && q != tokens.begin() && q != tokens.end()
                    && std::next(q) != tokens.end())
                {
                    auto lead = q;
                    if (absolute && lead->token == Token::ScopeResolution
                        && lead != tokens.begin())
                    {
                    }
                    auto prev = std::prev(lead)->token;
                    if ((prev == Token::KwClass || prev == Token::KwStruct
                         || prev == Token::KwUnion)
                        && ((chain.size() == 1 && !absolute
                             && std::next(q)->token == Token::Less)
                            || it->forest->contains("explicit-instantiation")))
                    {
                        safe = true;
                    }
                }
                if (native_std_ && !chain.empty() && chain.front() == "std"
                    && q != tokens.end()
                    && (template_function_region || concept_region
                        || simple_function
                        || (variable_initializer != tokens.end()
                            && q >= variable_initializer)))
                {
                    bool shadow =
                        template_parameters.contains(chain.front())
                        || simple_variable_parameters.contains(chain.front())
                        || variable_name == chain.front()
                        || meta_parameter == chain.front();
                    if (auto hits = potential_names.find(chain.front());
                        hits != potential_names.end())
                    {
                        for (auto rr : hits->second)
                        {
                            if (rr.begin < c.range.begin)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow || absolute)
                    {
                        auto root = qualified_lookup(
                            f.scope,
                            std::span<std::string const>(chain).first(1),
                            start + 1,
                            absolute
                        );
                        if (root.status == Status::Valid
                            && root.symbols
                                   == std::vector<SymbolId>{native_std_})
                        {
                            safe = true;
                        }
                    }
                }
                if (template_function_region && chain.size() == 1 && !absolute
                    && q != tokens.end())
                {
                    bool shadow = false, own = false;
                    if (auto hits = potential_names.find(decoded);
                        hits != potential_names.end())
                    {
                        for (auto r : hits->second)
                        {
                            if (r.begin >= q->range.begin)
                            {
                                break;
                            }
                            if (has_own_function && r == own_function)
                            {
                                own = true;
                                continue;
                            }
                            shadow = true;
                            break;
                        }
                    }
                    if (!shadow)
                    {
                        if (own)
                        {
                            own_function_name = true;
                        }
                        else
                        {
                            safe = true;
                        }
                    }
                }
                if ((plain_function_region || simple_namespace_region)
                    && !absolute && q != tokens.end() && !chain.empty())
                {
                    bool shadow = false;
                    if (auto hits = potential_names.find(chain.front());
                        hits != potential_names.end())
                    {
                        for (auto r : hits->second)
                        {
                            if (r.begin < c.range.begin)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        safe = true;
                    }
                }
                if (plain_class_region && chain.size() == 1 && !absolute
                    && !template_id && q != tokens.end() && q > class_body
                    && class_braces[q->range.begin] == 1)
                {
                    auto prev = q;
                    while (prev != class_body)
                    {
                        --prev;
                        if (prev->token == Token::KwFriend)
                        {
                            bool shadow = false;
                            if (auto hits = potential_names.find(decoded);
                                hits != potential_names.end())
                            {
                                for (auto rr : hits->second)
                                {
                                    if (rr.begin < prev->range.begin)
                                    {
                                        shadow = true;
                                        break;
                                    }
                                }
                            }
                            if (!shadow)
                            {
                                safe = true;
                            }
                            break;
                        }
                        if (prev->token != Token::Identifier
                            && prev->token != Token::Comma
                            && prev->token != Token::KwClass
                            && prev->token != Token::KwStruct
                            && prev->token != Token::KwUnion)
                        {
                            break;
                        }
                    }
                }
                if (plain_class_region && chain.size() == 1 && !absolute
                    && !template_id && q != tokens.end())
                {
                    auto head = decode(source.copy(tokens[ClassName].range));
                    bool self = head && *head == decoded;
                    bool shadow = false;
                    if (q > class_body)
                    {
                        for (auto kt = class_body; kt != q; ++kt)
                        {
                            if ((kt->token == Token::KwClass
                                 || kt->token == Token::KwStruct
                                 || kt->token == Token::KwUnion)
                                && std::next(kt) != tokens.end()
                                && std::next(kt)->token == Token::Identifier
                                && source.copy(std::next(kt)->range) == decoded)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        if (auto hits = potential_names.find(decoded);
                            hits != potential_names.end())
                        {
                            for (auto r : hits->second)
                            {
                                if (r.begin >= c.range.begin)
                                {
                                    break;
                                }
                                // Constructor declarator at member depth does
                                // not hide the injected-class-name in the body.
                                auto jt = std::lower_bound(
                                    tokens.begin(),
                                    tokens.end(),
                                    r.begin,
                                    [](auto& t, auto b)
                                    {
                                        return t.range.begin < b;
                                    }
                                );
                                if (self && jt != tokens.end() && jt->range == r
                                    && std::next(jt) != tokens.end()
                                    && std::next(jt)->token == Token::LeftParen)
                                {
                                    std::size_t braces = 0, parens = 0;
                                    for (auto k = tokens.begin(); k != jt; ++k)
                                    {
                                        if (k->token == Token::LeftBrace)
                                        {
                                            ++braces;
                                        }
                                        else if (
                                            k->token == Token::RightBrace
                                            && braces
                                        )
                                        {
                                            --braces;
                                        }
                                        if (k->token == Token::LeftParen)
                                        {
                                            ++parens;
                                        }
                                        else if (
                                            k->token == Token::RightParen
                                            && parens
                                        )
                                        {
                                            --parens;
                                        }
                                    }
                                    if (braces == 1 && !parens)
                                    {
                                        continue;
                                    }
                                }
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow && std::next(q) != tokens.end())
                    {
                        auto next     = std::next(q);
                        auto spelling = source.copy(next->range);
                        bool unnamed_param =
                            (next->token == Token::RightParen
                             || next->token == Token::Comma)
                            && q != tokens.begin()
                            && (std::prev(q)->token == Token::LeftParen
                                || std::prev(q)->token == Token::Comma);
                        if (next->token == Token::Identifier
                            || next->token == Token::KwOperator
                            || next->token == Token::ScopeResolution
                            || spelling == "*" || spelling == "&"
                            || spelling == "&&" || unnamed_param)
                        {
                            if (self)
                            {
                                injected = true;
                            }
                            else
                            {
                                safe = true;
                            }
                        }
                    }
                }
                // The base-clause of an ordinary top-level class precedes
                // all its member declarations. Resolve its type predicates
                // in the enclosing scope (or the injected class name).
                if (tokens.size() >= top_off + 4 && q != tokens.end()
                    && (tokens[top_off].token == Token::KwClass
                        || tokens[top_off].token == Token::KwStruct
                        || tokens[top_off].token == Token::KwUnion)
                    && tokens[top_off + 1].token == Token::Identifier
                    && (tokens[top_off + 2].token == Token::Colon
                        || (tokens.size() > top_off + 4
                            && tokens[top_off + 2].token == Token::Identifier
                            && source.copy(tokens[top_off + 2].range) == "final"
                            && tokens[top_off + 3].token == Token::Colon))
                    && q >= tokens.begin() + top_off + 3
                    && std::ranges::none_of(
                        std::ranges::subrange(tokens.begin(), q),
                        [](auto& t)
                        {
                            return t.token == Token::LeftBrace;
                        }
                    ))
                {
                    safe      = true;
                    auto head = decode(source.copy(tokens[top_off + 1].range));
                    if (!absolute && chain.size() == 1 && head
                        && *head == decoded)
                    {
                        injected = true;
                    }
                }
                if (simple_function && chain.size() > 1 && !absolute
                    && q != tokens.end())
                {
                    bool shadowed = false;
                    for (auto jt = tokens.begin(); jt != q; ++jt)
                    {
                        if (jt->token == Token::Identifier)
                        {
                            auto d = decode(source.copy(jt->range));
                            if (d && *d == chain.front())
                            {
                                auto nx = std::next(jt);
                                if (nx != tokens.end()
                                    && (nx->token == Token::Comma
                                        || nx->token == Token::RightParen
                                        || nx->token == Token::Assign
                                        || nx->token == Token::Semicolon
                                        || nx->token == Token::LeftBrace))
                                {
                                    shadowed = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (!shadowed)
                    {
                        safe = true;
                    }
                }
                if ((simple_function
                     || (simple_namespace_region
                         && it->forest->contains("function-definition")
                         && !it->forest->contains("lambda-expression")
                         && !it->forest->contains("requires-expression")))
                    && chain.size() == 1 && !absolute && q != tokens.end())
                {
                    auto        previous = q, first_mention = q;
                    std::size_t mentions = 0;
                    for (auto jt = tokens.begin(); jt != q; ++jt)
                    {
                        if (jt->token == Token::Identifier)
                        {
                            auto d = decode(source.copy(jt->range));
                            if (d && *d == decoded)
                            {
                                auto nx = std::next(jt);
                                if (q != tokens.begin()
                                    && std::prev(q)->token == Token::Reflect
                                    && nx != tokens.end()
                                    && nx->token == Token::Identifier)
                                {
                                    continue;
                                }
                                if (!mentions)
                                {
                                    first_mention = jt;
                                }
                                previous = jt;
                                ++mentions;
                            }
                        }
                    }
                    if (!mentions)
                    {
                        if (simple_function)
                        {
                            safe = true;
                        }
                    }
                    else
                    {
                        auto is_decl_prefix = [](Token t, std::string_view sp)
                        {
                            return t == Token::Star || sp == "&" || sp == "&&"
                                   || t == Token::KwConst
                                   || t == Token::KwVolatile
                                   || t == Token::KwAuto || t == Token::KwVoid
                                   || t == Token::KwBool || t == Token::KwChar
                                   || t == Token::KwChar8T
                                   || t == Token::KwChar16T
                                   || t == Token::KwChar32T
                                   || t == Token::KwWcharT
                                   || t == Token::KwShort || t == Token::KwInt
                                   || t == Token::KwLong || t == Token::KwSigned
                                   || t == Token::KwUnsigned
                                   || t == Token::KwFloat
                                   || t == Token::KwDouble
                                   || t == Token::KwStatic
                                   || t == Token::KwConstexpr;
                        };
                        auto first_brace = std::find_if(
                            tokens.begin(),
                            tokens.end(),
                            [](auto& t)
                            {
                                return t.token == Token::LeftBrace;
                            }
                        );
                        std::vector<std::size_t> brace_stack, paren_stack;
                        std::map<std::size_t, std::size_t> close_of,
                            paren_close_of;
                        for (std::size_t bi = 0; bi < tokens.size(); ++bi)
                        {
                            if (tokens[bi].token == Token::LeftBrace)
                            {
                                brace_stack.push_back(bi);
                            }
                            else if (
                                tokens[bi].token == Token::RightBrace
                                && !brace_stack.empty()
                            )
                            {
                                close_of[brace_stack.back()] = bi;
                                brace_stack.pop_back();
                            }
                            if (tokens[bi].token == Token::LeftParen)
                            {
                                paren_stack.push_back(bi);
                            }
                            else if (
                                tokens[bi].token == Token::RightParen
                                && !paren_stack.empty()
                            )
                            {
                                paren_close_of[paren_stack.back()] = bi;
                                paren_stack.pop_back();
                            }
                        }
                        std::size_t q_idx = std::size_t(q - tokens.begin());
                        for (auto jt = tokens.begin(); jt != q; ++jt)
                        {
                            if (jt->token != Token::Identifier)
                            {
                                continue;
                            }
                            auto d = decode(source.copy(jt->range));
                            if (!d || *d != decoded)
                            {
                                continue;
                            }
                            if (has_own_function && jt->range == own_function)
                            {
                                continue;
                            }
                            std::size_t j_idx =
                                std::size_t(jt - tokens.begin());
                            if (jt != tokens.begin()
                                && std::next(jt) != tokens.end())
                            {
                                std::optional<std::size_t> p_open;
                                for (auto& [op, cl] : paren_close_of)
                                {
                                    if (op < j_idx && j_idx < cl
                                        && (!p_open || op > *p_open))
                                    {
                                        p_open = op;
                                    }
                                }
                                if (p_open)
                                {
                                    std::size_t k =
                                        paren_close_of.at(*p_open) + 1;
                                    std::optional<std::size_t> body_open;
                                    while (k < tokens.size())
                                    {
                                        auto t = tokens[k].token;
                                        if (t == Token::LeftBrace)
                                        {
                                            if (close_of.contains(k))
                                            {
                                                body_open = k;
                                            }
                                            break;
                                        }
                                        if (t == Token::Semicolon
                                            || t == Token::Assign
                                            || t == Token::RightBrace
                                            || t == Token::RightParen)
                                        {
                                            break;
                                        }
                                        if (t == Token::LeftParen)
                                        {
                                            if (!paren_close_of.contains(k))
                                            {
                                                break;
                                            }
                                            k = paren_close_of.at(k) + 1;
                                            continue;
                                        }
                                        ++k;
                                    }
                                    if (body_open && *body_open < q_idx
                                        && q_idx < close_of.at(*body_open))
                                    {
                                        auto prev_tok = std::prev(jt),
                                             next_tok = std::next(jt);
                                        bool ok_prev =
                                            is_decl_prefix(
                                                prev_tok->token,
                                                source.copy(prev_tok->range)
                                            )
                                            || (prev_tok->token
                                                    == Token::Identifier
                                                && prev_tok != tokens.begin()
                                                && (std::prev(prev_tok)->token
                                                        == Token::LeftParen
                                                    || std::prev(prev_tok)
                                                               ->token
                                                           == Token::Comma
                                                    || std::prev(prev_tok)
                                                               ->token
                                                           == Token::KwConst
                                                    || std::prev(prev_tok)
                                                               ->token
                                                           == Token::KwVolatile
                                                    || std::prev(prev_tok)
                                                               ->token
                                                           == Token::
                                                               ScopeResolution));
                                        bool ok_next =
                                            next_tok->token == Token::Comma
                                            || next_tok->token
                                                   == Token::RightParen
                                            || next_tok->token == Token::Assign;
                                        if (ok_prev && ok_next)
                                        {
                                            local_array_name = true;
                                            break;
                                        }
                                    }
                                }
                                std::optional<std::size_t> enc;
                                for (auto& [op, cl] : close_of)
                                {
                                    if (op < j_idx && j_idx < cl
                                        && (!enc || op > *enc))
                                    {
                                        enc = op;
                                    }
                                }
                                if (enc && q_idx < close_of.at(*enc))
                                {
                                    auto prev_tok = std::prev(jt),
                                         next_tok = std::next(jt);
                                    bool ok_prev =
                                        is_decl_prefix(
                                            prev_tok->token,
                                            source.copy(prev_tok->range)
                                        )
                                        || (prev_tok->token == Token::Identifier
                                            && prev_tok != tokens.begin()
                                            && (std::prev(prev_tok)->token
                                                    == Token::LeftBrace
                                                || std::prev(prev_tok)->token
                                                       == Token::Semicolon
                                                || std::prev(prev_tok)->token
                                                       == Token::LeftParen
                                                || std::prev(prev_tok)->token
                                                       == Token::KwConst
                                                || std::prev(prev_tok)->token
                                                       == Token::KwVolatile
                                                || std::prev(prev_tok)->token
                                                       == Token::
                                                           ScopeResolution));
                                    bool ok_next =
                                        next_tok->token == Token::Assign
                                        || next_tok->token == Token::Semicolon
                                        || next_tok->token == Token::LeftBracket
                                        || next_tok->token == Token::LeftBrace;
                                    if (ok_prev && ok_next)
                                    {
                                        local_array_name = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    // Recognize only a simple outermost builtin integral array
                    // declaration, with no closing/opening brace between
                    // declaration and use.
                    if (mentions == 1 && previous != tokens.begin()
                        && std::distance(previous, q) >= 5
                        && std::prev(previous)->token == Token::KwInt
                        && std::next(previous)->token == Token::LeftBracket
                        && std::next(previous, 2)->token
                               == Token::IntegerLiteralDecimal
                        && std::next(previous, 3)->token == Token::RightBracket
                        && std::next(previous, 4)->token == Token::Semicolon)
                    {
                        auto prior = std::prev(previous);
                        bool boundary =
                            prior != tokens.begin()
                            && (std::prev(prior)->token == Token::LeftBrace
                                || std::prev(prior)->token == Token::Semicolon);
                        std::size_t braces   = 0;
                        bool        balanced = true;
                        for (auto jt = tokens.begin(); jt != previous; ++jt)
                        {
                            if (jt->token == Token::LeftBrace)
                            {
                                ++braces;
                            }
                            else if (jt->token == Token::RightBrace)
                            {
                                if (!braces)
                                {
                                    balanced = false;
                                    break;
                                }
                                --braces;
                            }
                        }
                        local_array_name =
                            boundary && balanced && braces == 1
                            && std::ranges::none_of(
                                std::ranges::subrange(previous, q),
                                [](auto& t)
                                {
                                    return t.token == Token::LeftBrace
                                           || t.token == Token::RightBrace;
                                }
                            );
                    }
                    if (!local_array_name && mentions == 1
                        && previous != tokens.begin() && q != tokens.end()
                        && q - previous >= 7
                        && std::prev(previous)->token == Token::KwInt
                        && std::next(previous)->token == Token::LeftBracket
                        && std::next(previous, 2)->token
                               == Token::IntegerLiteralDecimal
                        && std::next(previous, 3)->token == Token::RightBracket)
                    {
                        auto prior = std::prev(previous);
                        auto jt    = std::next(previous, 4);
                        if (jt != q && jt->token == Token::Assign)
                        {
                            ++jt;
                        }
                        unsigned depth = 0;
                        for (auto k = tokens.begin(); k != previous; ++k)
                        {
                            if (k->token == Token::LeftBrace)
                            {
                                ++depth;
                            }
                            else if (k->token == Token::RightBrace && depth)
                            {
                                --depth;
                            }
                        }
                        if (prior != tokens.begin()
                            && (std::prev(prior)->token == Token::LeftBrace
                                || std::prev(prior)->token == Token::Semicolon)
                            && depth == 1 && jt != q
                            && jt->token == Token::LeftBrace)
                        {
                            ++jt;
                            while (jt != q
                                   && (jt->token == Token::IntegerLiteralDecimal
                                       || jt->token == Token::Comma))
                            {
                                ++jt;
                            }
                            if (jt != q && jt->token == Token::RightBrace
                                && ++jt != q && jt->token == Token::Semicolon
                                && std::ranges::none_of(
                                    std::ranges::subrange(jt, q),
                                    [](auto& t)
                                    {
                                        return t.token == Token::LeftBrace
                                               || t.token == Token::RightBrace;
                                    }
                                ))
                            {
                                local_array_name = true;
                            }
                        }
                    }
                    if (!local_array_name && mentions == 1
                        && previous != tokens.begin() && q != tokens.end()
                        && std::distance(previous, q) >= 5
                        && (std::prev(previous)->token == Token::KwChar
                            || std::prev(previous)->token == Token::KwChar8T)
                        && std::next(previous)->token == Token::LeftBracket)
                    {
                        auto jt = std::next(previous, 2);
                        if (jt != q
                            && jt->token == Token::IntegerLiteralDecimal)
                        {
                            ++jt;
                        }
                        if (jt != q && jt->token == Token::RightBracket
                            && ++jt != q && jt->token == Token::Assign)
                        {
                            ++jt;
                            auto first = jt;
                            while (jt != q && jt->token >= Token::StringLiteral
                                   && jt->token <= Token::RawStringLiteralWide)
                            {
                                ++jt;
                            }
                            auto prior = std::prev(previous);
                            bool boundary =
                                prior != tokens.begin()
                                && (std::prev(prior)->token == Token::LeftBrace
                                    || std::prev(prior)->token
                                           == Token::Semicolon);
                            unsigned depth = 0;
                            for (auto it = tokens.begin(); it != previous; ++it)
                            {
                                if (it->token == Token::LeftBrace)
                                {
                                    ++depth;
                                }
                                else if (
                                    it->token == Token::RightBrace && depth
                                )
                                {
                                    --depth;
                                }
                            }
                            if (boundary && depth == 1 && jt != first && jt != q
                                && jt->token == Token::Semicolon
                                && std::ranges::none_of(
                                    std::ranges::subrange(jt, q),
                                    [](auto& t)
                                    {
                                        return t.token == Token::LeftBrace
                                               || t.token == Token::RightBrace;
                                    }
                                ))
                            {
                                local_array_name = true;
                            }
                        }
                    }
                    // A previous unambiguous outer-block `KnownType
                    // value{...};` makes `KnownType copy(value);` an object
                    // initializer, or `value(...)` an operator() call, not a
                    // type name.
                    if (!local_array_name && mentions >= 1
                        && first_mention != tokens.begin()
                        && std::distance(first_mention, q) >= 5
                        && std::prev(first_mention)->token == Token::Identifier
                        && std::next(first_mention)->token == Token::LeftBrace
                        && q != tokens.begin() && std::next(q) != tokens.end()
                        && ((std::prev(q)->token == Token::LeftParen
                             && std::next(q)->token == Token::RightParen)
                            || std::next(q)->token == Token::LeftParen))
                    {
                        auto type_token = std::prev(first_mention),
                             boundary   = type_token;
                        if (boundary != tokens.begin()
                            && std::prev(boundary)->token == Token::KwConst)
                        {
                            --boundary;
                        }
                        auto name_ = decode(source.copy(type_token->range));
                        bool known = false;
                        if (name_ && boundary != tokens.begin()
                            && (std::prev(boundary)->token == Token::LeftBrace
                                || std::prev(boundary)->token
                                       == Token::Semicolon))
                        {
                            bool shadow = false;
                            if (auto hits = potential_names.find(*name_);
                                hits != potential_names.end())
                            {
                                for (auto r : hits->second)
                                {
                                    if (r.begin < type_token->range.begin)
                                    {
                                        shadow = true;
                                        break;
                                    }
                                }
                            }
                            if (!shadow)
                            {
                                auto found = lookup(f.scope, *name_, start);
                                known =
                                    found.status == Status::Valid
                                    && found.symbols.size() == 1
                                    && scopes_.get(found.symbols.front()).kind
                                           == NameKind::Type;
                            }
                        }
                        std::size_t depth    = 0;
                        bool        balanced = true;
                        for (auto jt = tokens.begin(); jt != first_mention;
                             ++jt)
                        {
                            if (jt->token == Token::LeftBrace)
                            {
                                ++depth;
                            }
                            else if (jt->token == Token::RightBrace)
                            {
                                if (!depth)
                                {
                                    balanced = false;
                                    break;
                                }
                                --depth;
                            }
                        }
                        if (known && balanced && depth == 1)
                        {
                            std::size_t braces = 0;
                            auto        jt     = std::next(first_mention);
                            for (; jt != q; ++jt)
                            {
                                if (jt->token == Token::LeftBrace)
                                {
                                    ++braces;
                                }
                                else if (
                                    jt->token == Token::RightBrace && braces
                                    && !--braces
                                )
                                {
                                    ++jt;
                                    break;
                                }
                            }
                            bool redecl = false;
                            if (auto hits = potential_names.find(decoded);
                                hits != potential_names.end())
                            {
                                for (auto r : hits->second)
                                {
                                    if (r.begin > first_mention->range.begin
                                        && r.begin < q->range.begin)
                                    {
                                        redecl = true;
                                        break;
                                    }
                                }
                            }
                            if (jt != q && jt->token == Token::Semicolon
                                && !redecl)
                            {
                                local_array_name = true;
                            }
                        }
                    }
                }
                if (simple_namespace_region && !absolute && chain.size() == 1
                    && !template_id)
                {
                    if (auto known = region_names.find(decoded);
                        known != region_names.end()
                        && known->second.second.begin < c.range.begin)
                    {
                        bool shadow = false;
                        if (auto hits = potential_names.find(decoded);
                            hits != potential_names.end())
                        {
                            for (auto range : hits->second)
                            {
                                if (range.begin >= c.range.begin)
                                {
                                    break;
                                }
                                if (range != known->second.second
                                    && range.begin > known->second.second.begin)
                                {
                                    auto jt = std::lower_bound(
                                        tokens.begin(),
                                        tokens.end(),
                                        range.begin,
                                        [](auto& t, auto b)
                                        {
                                            return t.range.begin < b;
                                        }
                                    );
                                    if (known->second.first == NameKind::Type
                                        && jt != tokens.end()
                                        && jt->range == range
                                        && std::next(jt) != tokens.end()
                                        && std::next(jt)->token
                                               == Token::LeftParen)
                                    {
                                        std::size_t braces = 0, parens = 0;
                                        for (auto k = tokens.begin(); k != jt;
                                             ++k)
                                        {
                                            if (k->token == Token::LeftBrace)
                                            {
                                                ++braces;
                                            }
                                            else if (
                                                k->token == Token::RightBrace
                                                && braces
                                            )
                                            {
                                                --braces;
                                            }
                                            if (k->token == Token::LeftParen)
                                            {
                                                ++parens;
                                            }
                                            else if (
                                                k->token == Token::RightParen
                                                && parens
                                            )
                                            {
                                                --parens;
                                            }
                                        }
                                        if (braces == 2 && !parens)
                                        {
                                            continue;
                                        }
                                    }
                                    shadow = true;
                                    break;
                                }
                            }
                        }
                        if (!shadow)
                        {
                            name      = known->second.first;
                            named     = true;
                            has_scope = name == NameKind::Type
                                        || name == NameKind::Namespace;
                        }
                    }
                }
                if (simple_namespace_region && !absolute && chain.size() == 2
                    && !template_id)
                {
                    if (auto nit = nested_ns_names.find(chain[0]);
                        nit != nested_ns_names.end())
                    {
                        if (auto known = nit->second.find(chain[1]);
                            known != nit->second.end()
                            && known->second.second.begin < c.range.begin)
                        {
                            name      = known->second.first;
                            named     = true;
                            has_scope = name == NameKind::Type
                                        || name == NameKind::Namespace;
                        }
                    }
                }
                if (plain_class_region && chain.size() == 1 && !absolute
                    && !template_id && q != tokens.end()
                    && std::next(q) != tokens.end()
                    && std::next(q)->token == Token::LeftParen
                    && class_method_names.contains(decoded)
                    && !class_type_names.contains(decoded)
                    && !(
                        q != tokens.begin()
                        && source.copy(std::prev(q)->range) == "~"
                    )
                    && class_braces[q->range.begin] > 1)
                {
                    bool shadow = false;
                    if (auto hits = potential_names.find(decoded);
                        hits != potential_names.end())
                    {
                        for (auto rr : hits->second)
                        {
                            if (rr.begin < q->range.begin
                                && class_braces[rr.begin] > 1)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        name  = NameKind::Function;
                        named = true;
                    }
                }
                // Complete-class lookup precedes surrounding lexical
                // names. Establish the function-name predicate for an
                // unshadowed inherited member of a known direct base.
                if (!named && plain_class_region && chain.size() == 1
                    && !absolute && !template_id && q != tokens.end()
                    && q > class_body && std::next(q) != tokens.end()
                    && std::next(q)->token == Token::LeftParen
                    && class_braces[q->range.begin] > 1)
                {
                    bool shadow = false;
                    if (auto hits = potential_names.find(decoded);
                        hits != potential_names.end())
                    {
                        for (auto rr : hits->second)
                        {
                            auto depth = class_braces[rr.begin];
                            if (rr.begin > class_body->range.begin
                                && (depth == 1
                                    || (depth > 1
                                        && rr.begin < q->range.begin)))
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        for (auto& base : simple_bases)
                        {
                            auto found = lookup(f.scope, base, start);
                            if (found.status == Status::Valid
                                && found.symbols.size() == 1)
                            {
                                auto& d = scopes_.get(found.symbols.front());
                                if (d.kind == NameKind::Type
                                    && method_name_evidence(d.type, decoded))
                                {
                                    name  = NameKind::Function;
                                    named = true;
                                    break;
                                }
                            }
                        }
                    }
                }
                // For a proven ordinary class head, resolve qualified calls
                // through any unshadowed direct base known in the enclosing
                // scope.
                if (!named && plain_class_region && !absolute && !template_id
                    && q != tokens.end() && q > class_body
                    && std::ranges::find(simple_bases, chain.front())
                           != simple_bases.end())
                {
                    bool shadow = false;
                    if (auto hits = potential_names.find(chain.front());
                        hits != potential_names.end())
                    {
                        for (auto rr : hits->second)
                        {
                            if (rr.begin > class_body->range.begin
                                && rr.begin < q->range.begin)
                            {
                                shadow = true;
                                break;
                            }
                        }
                    }
                    if (!shadow)
                    {
                        auto found = lookup(f.scope, chain.front(), start);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1)
                        {
                            auto& d = scopes_.get(found.symbols.front());
                            if (d.kind == NameKind::Type
                                && types_.record(d.type))
                            {
                                if (chain.size() == 1
                                    && kind == cfg::Predicate::ScopeName
                                    && std::next(q) != tokens.end()
                                    && std::next(q)->token
                                           == Token::ScopeResolution)
                                {
                                    name      = NameKind::Type;
                                    named     = true;
                                    has_scope = true;
                                }
                                if (chain.size() == 2 && tokens.end() - q >= 4
                                    && std::next(q)->token
                                           == Token::ScopeResolution
                                    && std::next(q, 2)->token
                                           == Token::Identifier
                                    && std::next(q, 3)->token
                                           == Token::LeftParen
                                    && method_name_evidence(
                                        d.type,
                                        chain.back()
                                    ))
                                {
                                    name  = NameKind::Function;
                                    named = true;
                                }
                            }
                        }
                    }
                }
                // Narrow evidence for an earlier unambiguous member alias.
                if (!named && !absolute && !template_id && chain.size() == 1
                    && class_body != tokens.end() && q != tokens.end()
                    && q > class_body)
                {
                    unsigned depth = 0;
                    bool     alias = false, shadow = false;
                    for (auto jt = class_body; jt != q; ++jt)
                    {
                        if (jt->token == Token::LeftBrace)
                        {
                            ++depth;
                            continue;
                        }
                        if (jt->token == Token::RightBrace)
                        {
                            if (depth)
                            {
                                --depth;
                            }
                            continue;
                        }
                        if (depth == 1 && jt->token == Token::KwUsing
                            && q - jt >= 5
                            && std::next(jt)->token == Token::Identifier
                            && std::next(jt, 2)->token == Token::Assign)
                        {
                            auto rhs = std::next(jt, 3);
                            auto t   = rhs->token;
                            auto name_ =
                                decode(source.copy(std::next(jt)->range));
                            if (name_ && *name_ == decoded
                                && (t == Token::KwInt || t == Token::KwBool
                                    || t == Token::KwChar || t == Token::KwFloat
                                    || t == Token::KwDouble
                                    || t == Token::KwLong
                                    || t == Token::KwShort)
                                && std::next(rhs)->token == Token::Semicolon)
                            {
                                if (alias || shadow)
                                {
                                    shadow = true;
                                    break;
                                }
                                alias = true;
                                jt    = std::next(rhs);
                                continue;
                            }
                        }
                        if (jt->token == Token::Identifier)
                        {
                            auto n = decode(source.copy(jt->range));
                            if (n && *n == decoded)
                            {
                                shadow = true;
                            }
                        }
                    }
                    if (alias && !shadow && depth == 1)
                    {
                        name  = NameKind::Type;
                        named = true;
                    }
                }
                if (!named && !absolute && chain.size() == 1
                    && q != tokens.end())
                {
                    if (auto fact =
                            namespace_template_facts.find(q->range.begin);
                        fact != namespace_template_facts.end())
                    {
                        name  = fact->second;
                        named = true;
                    }
                }
                if (!named && !absolute && !template_id && chain.size() == 1
                    && q != tokens.end()
                    && it->forest->contains("expansion-statement"))
                {
                    for (auto& ex : it->forest->nodes())
                    {
                        if (ex.kind != pg::ForestKind::Symbol
                            || ex.symbol != grammar_symbol("expansion-statement")
                            || c.range.begin <= ex.range.begin
                            || c.range.end() > ex.range.end())
                        {
                            continue;
                        }
                        auto h = std::lower_bound(
                            tokens.begin(),
                            tokens.end(),
                            ex.range.begin,
                            [](auto& t, auto b)
                            {
                                return t.range.begin < b;
                            }
                        );
                        auto end = std::lower_bound(
                            tokens.begin(),
                            tokens.end(),
                            ex.range.end(),
                            [](auto& t, auto b)
                            {
                                return t.range.begin < b;
                            }
                        );
                        if (end - h < 9 || h->token != Token::KwTemplate
                            || h[1].token != Token::KwFor
                            || h[2].token != Token::LeftParen
                            || h[3].token != Token::KwAuto
                            || h[4].token != Token::Identifier
                            || h[5].token != Token::Colon
                            || source.copy(h[4].range) != decoded)
                        {
                            continue;
                        }
                        auto     body   = h + 6;
                        unsigned parens = 1;
                        for (; body != end; ++body)
                        {
                            if (body->token == Token::LeftParen)
                            {
                                ++parens;
                            }
                            else if (
                                body->token == Token::RightParen && !--parens
                            )
                            {
                                ++body;
                                break;
                            }
                        }
                        if (body == end || body->token != Token::LeftBrace
                            || q <= body || q >= end)
                        {
                            continue;
                        }
                        bool shadow = false;
                        for (auto& candidate : it->forest->nodes())
                        {
                            if (candidate.kind == pg::ForestKind::Symbol
                                && (candidate.symbol
                                        == grammar_symbol("declarator-id")
                                    || candidate.symbol
                                           == grammar_symbol("sb-identifier"))
                                && candidate.range.begin > body->range.begin
                                && candidate.range.begin < c.range.begin
                                && source.copy(candidate.range) == decoded)
                            {
                                shadow = true;
                                break;
                            }
                        }
                        if (!shadow)
                        {
                            name  = NameKind::Variable;
                            named = true;
                            break;
                        }
                    }
                }
                if (!named && !absolute && chain.size() == 1
                    && !variable_tt_names.empty())
                {
                    if (auto a = variable_tt_names.find(decoded);
                        a != variable_tt_names.end()
                        && a->second.end() < c.range.begin)
                    {
                        name                   = NameKind::Template;
                        named                  = true;
                        variable_template_name = true;
                    }
                    else if (
                        !template_id && q != tokens.end() && q != tokens.begin()
                        && std::prev(q)->token == Token::Assign
                    )
                    {
                        auto found = lookup(f.scope, decoded, start + 1);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1
                            && variable_templates_.contains(
                                found.symbols.front()
                            ))
                        {
                            name                   = NameKind::Template;
                            named                  = true;
                            variable_template_name = true;
                        }
                    }
                }
                if (!named && !absolute && chain.size() == 1
                    && !concept_tt_names.empty())
                {
                    if (auto a = concept_tt_names.find(decoded);
                        a != concept_tt_names.end()
                        && a->second.end() < c.range.begin)
                    {
                        name  = NameKind::Concept;
                        named = true;
                    }
                    else if (
                        !template_id && q != tokens.end() && q != tokens.begin()
                        && std::prev(q)->token == Token::Assign
                    )
                    {
                        auto found = lookup(f.scope, decoded, start + 1);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1
                            && concepts_.contains(found.symbols.front()))
                        {
                            name  = NameKind::Concept;
                            named = true;
                        }
                    }
                }
                if (!named && !absolute && chain.size() == 1
                    && !tt_names.empty())
                {
                    if (auto a = tt_names.find(decoded);
                        a != tt_names.end() && a->second.end() < c.range.begin)
                    {
                        name  = NameKind::Template;
                        named = true;
                    }
                    else if (
                        !template_id && q != tokens.end() && q != tokens.begin()
                        && std::prev(q)->token == Token::Assign
                        && before.find("using ") == std::string_view::npos
                    )
                    {
                        auto found = lookup(f.scope, decoded, start + 1);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1
                            && unary_alias_templates_.contains(
                                found.symbols.front()
                            ))
                        {
                            name  = NameKind::Template;
                            named = true;
                        }
                    }
                }
                // Whole-unit module mode has no previously committed regions.
                // A preceding unambiguous namespace-scope zero-argument
                // function definition can establish a later static_assert call.
                if (!named && !absolute && !template_id && chain.size() == 1
                    && q != tokens.end() && std::next(q) != tokens.end()
                    && std::next(q)->token == Token::LeftParen
                    && it->forest->contains("translation-unit")
                    && it->forest->contains("module-declaration"))
                {
                    bool assertion = false;
                    for (auto& r : it->forest->nodes())
                    {
                        if (r.kind == pg::ForestKind::Symbol
                            && r.symbol
                                   == grammar_symbol("static_assert-declaration")
                            && r.range.begin < c.range.begin
                            && r.range.end() >= c.range.end())
                        {
                            assertion = true;
                            break;
                        }
                    }
                    if (assertion)
                    {
                        std::optional<ast::ByteRange> def;
                        bool                          ambiguous = false;
                        unsigned                      braces    = 0;
                        for (auto h = tokens.begin(); h != q; ++h)
                        {
                            if (h->token == Token::LeftBrace)
                            {
                                ++braces;
                                continue;
                            }
                            if (h->token == Token::RightBrace)
                            {
                                if (braces)
                                {
                                    --braces;
                                }
                                continue;
                            }
                            if (braces || h->token != Token::Identifier
                                || source.copy(h->range) != decoded)
                            {
                                continue;
                            }
                            if (h != tokens.begin() && q - h >= 4
                                && std::prev(h)->token == Token::KwInt
                                && h[1].token == Token::LeftParen
                                && h[2].token == Token::RightParen
                                && h[3].token == Token::LeftBrace && !def)
                            {
                                bool actual = false;
                                for (auto& node : it->forest->nodes())
                                {
                                    if (node.kind == pg::ForestKind::Symbol
                                        && node.symbol
                                               == cfg::Find(
                                                   "function-definition"
                                               )
                                        && node.range.begin <= h->range.begin
                                        && node.range.end() < c.range.begin
                                        && node.range.end() > h[3].range.begin)
                                    {
                                        actual = true;
                                        break;
                                    }
                                }
                                if (actual)
                                {
                                    def = h->range;
                                    continue;
                                }
                            }
                            ambiguous = true;
                            break;
                        }
                        if (def && !ambiguous)
                        {
                            name  = NameKind::Function;
                            named = true;
                        }
                    }
                }
                if (!named && variable_initializer != tokens.end()
                    && q >= variable_initializer && q != tokens.end()
                    && chain.size() == 1 && !absolute)
                {
                    if (auto parameter =
                            simple_variable_parameters.find(decoded);
                        parameter != simple_variable_parameters.end()
                        && !template_id)
                    {
                        name  = parameter->second;
                        named = true;
                    }
                    else if (decoded != variable_name)
                    {
                        safe = true;
                    }
                }
                // Only the proved head type and a declaration-free
                // concept/variable initializer receive these extra facts.
                // Function-body name resolution continues to use the ordinary
                // shadowing checks.
                if (!named && meta_head && !absolute && chain.size() == 1
                    && !template_id && q != tokens.end())
                {
                    if (q->range == meta_head->first && known_meta_type(*q))
                    {
                        name  = NameKind::Type;
                        named = true;
                    }
                    else if (
                        decoded == meta_parameter && q >= head_end
                        && ((concept_region
                             && before.find('=') != std::string_view::npos)
                            || template_function_region)
                        && !it->forest->contains("requires-expression")
                    )
                    {
                        bool shadow = false;
                        if (auto hits = potential_names.find(decoded);
                            hits != potential_names.end())
                        {
                            for (auto r : hits->second)
                            {
                                if (r.begin > head_end->range.end()
                                    && r.begin < q->range.begin)
                                {
                                    shadow = true;
                                    break;
                                }
                            }
                        }
                        if (!shadow)
                        {
                            name  = NameKind::Variable;
                            named = true;
                        }
                    }
                }
                if (named)
                {
                }
                else if (local_array_name)
                {
                    name  = NameKind::Variable;
                    named = true;
                }
                else if (injected)
                {
                    name      = NameKind::Type;
                    named     = true;
                    has_scope = true;
                }
                else if (own_function_name)
                {
                    name  = NameKind::Template;
                    named = true;
                }
                else if (
                    !region_fn_template_name.empty() && q != tokens.end()
                    && (template_id
                        || (std::next(q) != tokens.end()
                            && std::next(q)->token == Token::Less))
                    && ((!absolute && chain.size() == 1
                         && decoded == region_fn_template_name)
                        || is_enclosing_self_call(chain, absolute))
                )
                {
                    name              = NameKind::Template;
                    named             = true;
                    own_function_name = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && has_region_type_param(decoded, c.range.begin)
                )
                {
                    name      = NameKind::Type;
                    named     = true;
                    has_scope = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && (has_region_value_param(decoded, c.range.begin)
                        || has_local_value(decoded, c.range.begin))
                )
                {
                    name  = NameKind::Variable;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && local_type_aliases.contains(decoded)
                    && local_type_aliases.at(decoded) < c.range.begin
                    && !(
                        q != tokens.end() && std::next(q) != tokens.end()
                        && std::next(q)->token == Token::Less
                    )
                )
                {
                    name      = NameKind::Type;
                    named     = true;
                    has_scope = true;
                }
                else if (
                    !absolute && chain.size() == 1
                    && local_alias_templates.contains(decoded)
                    && local_alias_templates.at(decoded) < c.range.begin
                )
                {
                    name  = NameKind::Template;
                    named = true;
                }
                else if (
                    !absolute
                    && (chain.size() == 1
                        || (chain.size() == 2 && !region_class_name.empty()
                            && chain[0] == region_class_name))
                    && any_class_body != tokens.end() && q != tokens.end()
                    && q > any_class_body && class_type_names.contains(decoded)
                )
                {
                    auto after_tok = std::lower_bound(
                        tokens.begin(),
                        tokens.end(),
                        c.range.end(),
                        [](auto& t, auto b)
                        {
                            return t.range.begin < b;
                        }
                    );
                    bool next_lt = after_tok != tokens.end()
                                   && after_tok->token == Token::Less;
                    name         = (template_id || next_lt) ? NameKind::Template
                                                            : NameKind::Type;
                    named        = true;
                    has_scope    = true;
                }
                else if (
                    !absolute && chain.size() >= 2
                    && any_class_body != tokens.end() && q != tokens.end()
                    && q > any_class_body && class_type_map.contains(chain[0])
                )
                {
                    TypeId cur_t = class_type_map.at(chain[0]);
                    bool   ok_ch = true;
                    for (std::size_t ci = 1; ci < chain.size(); ++ci)
                    {
                        try
                        {
                            (void)ensure_complete_record(cur_t);
                        }
                        catch (...)
                        {}
                        auto u_t = types_.unqualify(cur_t);
                        if (types_.get(u_t).kind != TypeKind::Record)
                        {
                            ok_ch = false;
                            break;
                        }
                        auto sit = nominal_scopes_.find(types_.get(u_t).entity);
                        if (sit == nominal_scopes_.end())
                        {
                            ok_ch = false;
                            break;
                        }
                        auto syms = scopes_.existing(sit->second, chain[ci]);
                        if (syms.empty())
                        {
                            ok_ch = false;
                            break;
                        }
                        auto& first = scopes_.get(syms.front());
                        if (ci + 1 < chain.size())
                        {
                            if (first.kind != NameKind::Type || !first.type)
                            {
                                ok_ch = false;
                                break;
                            }
                            cur_t = first.type;
                        }
                        else
                        {
                            name      = first.kind;
                            named     = true;
                            has_scope = bool(first.member_scope);
                            if (!has_scope && first.kind == NameKind::Type
                                && first.type)
                            {
                                auto uk =
                                    types_.get(types_.unqualify(first.type))
                                        .kind;
                                has_scope =
                                    (uk == TypeKind::Record
                                     || uk == TypeKind::Enum
                                     || uk == TypeKind::Dependent);
                            }
                            for (auto sid : syms)
                            {
                                if (scopes_.get(sid).kind != first.kind)
                                {
                                    named = false;
                                }
                            }
                            if (!named
                                && std::ranges::all_of(
                                    syms,
                                    [&](auto sid)
                                    {
                                        auto& d = scopes_.get(sid);
                                        return d.kind == NameKind::Function
                                               || (d.kind == NameKind::Template
                                                   && d.function_template);
                                    }
                                ))
                            {
                                name  = NameKind::Function;
                                named = true;
                            }
                        }
                    }
                    (void)ok_ch;
                }
                else if (
                    !absolute && chain.size() == 1 && !region_class_name.empty()
                    && decoded == region_class_name && q != tokens.end()
                    && (template_id
                        || (std::next(q) != tokens.end()
                            && std::next(q)->token == Token::Less))
                )
                {
                    name      = NameKind::Template;
                    named     = true;
                    has_scope = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && any_class_body != tokens.end() && q != tokens.end()
                    && q > any_class_body && class_field_names.contains(decoded)
                )
                {
                    name  = NameKind::Variable;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && any_class_body != tokens.end() && q != tokens.end()
                    && q > any_class_body
                    && class_method_names.contains(decoded)
                    && !class_type_names.contains(decoded)
                    && std::next(q) != tokens.end()
                    && std::next(q)->token == Token::LeftParen
                    && !(
                        q != tokens.begin()
                        && std::prev(q)->token == Token::KwOperator
                    )
                )
                {
                    name  = NameKind::Function;
                    named = true;
                }
                else if (
                    !absolute && chain.size() == 1
                    && any_class_body != tokens.end() && q != tokens.end()
                    && q > any_class_body
                    && class_method_names.contains(decoded)
                    && !class_type_names.contains(decoded)
                    && (template_id
                        || (std::next(q) != tokens.end()
                            && std::next(q)->token == Token::Less))
                )
                {
                    name  = NameKind::Template;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && (decoded == "__ORDER_LITTLE_ENDIAN__"
                        || decoded == "__ORDER_BIG_ENDIAN__"
                        || decoded == "__BYTE_ORDER__"
                        || decoded == "__ATOMIC_RELAXED"
                        || decoded == "__ATOMIC_CONSUME"
                        || decoded == "__ATOMIC_ACQUIRE"
                        || decoded == "__ATOMIC_RELEASE"
                        || decoded == "__ATOMIC_ACQ_REL"
                        || decoded == "__ATOMIC_SEQ_CST"
                        || decoded == "__PRETTY_FUNCTION__"
                        || decoded == "__FUNCTION__" || decoded == "__FILE__"
                        || decoded == "__LINE__")
                )
                {
                    name  = NameKind::Variable;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && decoded == "__builtin_va_list"
                )
                {
                    name  = NameKind::Type;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && (decoded == "__builtin_launder"
                        || decoded == "__builtin_va_start"
                        || decoded == "__builtin_va_end"
                        || decoded == "__builtin_va_copy"
                        || decoded == "__builtin_addressof"
                        || decoded == "__luna_platform_type"
                        || decoded == "__luna_architecture_type"
                        || decoded == "__builtin_is_constant_evaluated"
                        || decoded == "__builtin_is_within_lifetime"
                        || decoded == "__builtin_bswap16"
                        || decoded == "__builtin_bswap32"
                        || decoded == "__builtin_bswap64"
                        || decoded == "__builtin_clz"
                        || decoded == "__builtin_clzll"
                        || decoded == "__builtin_ctz"
                        || decoded == "__builtin_ctzll"
                        || decoded == "__builtin_popcount"
                        || decoded == "__builtin_popcountll"
                        || decoded == "__builtin_FILE"
                        || decoded == "__builtin_FUNCTION"
                        || decoded == "__builtin_LINE"
                        || decoded == "__builtin_COLUMN"
                        || decoded == "__builtin_debugtrap"
                        || decoded == "__builtin_trap"
                        || decoded == "__builtin_ia32_pause"
                        || decoded == "__luna_pause" || decoded == "__luna_ud2"
                        || decoded == "__builtin_readgsqword"
                        || decoded == "__luna_readgs64"
                        || decoded == "__builtin_huge_valf"
                        || decoded == "__builtin_huge_val"
                        || decoded == "__builtin_nanf"
                        || decoded == "__builtin_nan"
                        || decoded == "__builtin_inff"
                        || decoded == "__builtin_inf"
                        || decoded == "__builtin_isnan"
                        || decoded == "__builtin_isinf"
                        || decoded == "__builtin_isfinite"
                        || decoded == "__builtin_isnormal"
                        || decoded == "__builtin_signbit"
                        || decoded == "__builtin_fabs"
                        || decoded == "__builtin_fabsf"
                        || decoded == "__builtin_fabsl"
                        || decoded == "__builtin_copysign"
                        || decoded == "__builtin_copysignf"
                        || decoded == "__builtin_copysignl"
                        || decoded == "__builtin_coro_done"
                        || decoded == "__builtin_coro_resume"
                        || decoded == "__builtin_coro_destroy"
                        || decoded == "__builtin_add_overflow"
                        || decoded == "__builtin_sub_overflow"
                        || decoded == "__builtin_mul_overflow"
                        || decoded == "__atomic_add_fetch"
                        || decoded == "__atomic_sub_fetch"
                        || decoded == "__atomic_fetch_sub"
                        || decoded == "__atomic_fetch_add"
                        || decoded == "__atomic_fetch_and"
                        || decoded == "__atomic_fetch_or"
                        || decoded == "__atomic_fetch_xor"
                        || decoded == "__atomic_load_n"
                        || decoded == "__atomic_store_n"
                        || decoded == "__atomic_exchange_n"
                        || decoded == "__atomic_compare_exchange_n"
                        || decoded == "__atomic_load"
                        || decoded == "__atomic_store"
                        || decoded == "__atomic_exchange"
                        || decoded == "__atomic_compare_exchange"
                        || decoded == "__atomic_thread_fence"
                        || decoded == "__atomic_signal_fence"
                        || decoded == "__atomic_always_lock_free"
                        || decoded == "__atomic_is_lock_free"
                        || decoded == "__atomic_test_and_set"
                        || decoded == "__atomic_clear")
                )
                {
                    name  = NameKind::Function;
                    named = true;
                }
                else if (
                    !template_id && !absolute && chain.size() == 1
                    && simple_head && q >= head_end
                    && value_packs.contains(decoded)
                    && (plain_function_template || plain_class_template
                        || plain_deduction_guide
                        || before.find("using") != std::string_view::npos)
                )
                {
                    name  = NameKind::Variable;
                    named = true;
                }
                else if (
                    !template_id && (chain.size() == 1)
                    && (template_parameters.contains(decoded)
                        || type_packs.contains(decoded))
                    && (before.find("using") != std::string_view::npos
                        || plain_class_template || plain_function_template
                        || plain_deduction_guide || plain_concept
                        || (simple_head && q >= head_end
                            && tokens.end() - head_end >= 4
                            && (std::next(head_end)->token == Token::KwConstexpr
                                || (std::next(head_end)->token
                                        == Token::KwInline
                                    && std::next(head_end, 2)->token
                                           == Token::KwConstexpr))
                            && !it->forest->contains("function-definition")
                            && !it->forest->contains("class-specifier")))
                )
                {
                    name  = NameKind::Type;
                    named = true;
                }
                else if (safe && !chain.empty())
                {
                    // A prior declaration may end exactly at this region start.
                    // Query just inside the region (exclusive lookup point),
                    // never at a later token where local declarations may
                    // exist.
                    auto found = qualified_lookup(
                        simple_namespace_region ? evidence_scope : f.scope,
                        chain,
                        start + 1,
                        absolute
                    );
                    if (found.status == Status::Valid && !found.symbols.empty())
                    {
                        auto& first = scopes_.get(found.symbols[0]);
                        name        = first.kind;
                        named       = true;
                        has_scope   = bool(first.member_scope);
                        if (!has_scope && first.kind == NameKind::Type
                            && first.type)
                        {
                            auto uk =
                                types_.get(types_.unqualify(first.type)).kind;
                            has_scope =
                                (uk == TypeKind::Record || uk == TypeKind::Enum
                                 || uk == TypeKind::Dependent);
                        }
                        for (auto id : found.symbols)
                        {
                            if (scopes_.get(id).kind != first.kind)
                            {
                                named = false;
                            }
                        }
                        if (!named
                            && std::ranges::all_of(
                                found.symbols,
                                [&](auto id)
                                {
                                    auto& d = scopes_.get(id);
                                    return d.kind == NameKind::Function
                                           || (d.kind == NameKind::Template
                                               && d.function_template);
                                }
                            ))
                        {
                            name      = template_id ? NameKind::Template
                                                    : NameKind::Function;
                            named     = true;
                            has_scope = false;
                        }
                    }
                    else if (
                        found.status == Status::Invalid && !absolute
                        && chain.size() == 1 && !template_id
                        && q != tokens.end() && std::next(q) != tokens.end()
                        && std::next(q)->token == Token::LeftParen
                        && (plain_function_region || static_assert_context
                            || simple_namespace_region
                            || any_class_body != tokens.end())
                    )
                    {
                        // An unqualified call may be found exclusively by ADL.
                        // Refute the competing type-name parse only after
                        // ordinary lookup and possible shadowing were checked.
                        name  = NameKind::Function;
                        named = true;
                    }
                }
                // General fallback for non-shadowed names in any region (class
                // templates, function templates, lambdas, etc.)
                if (!named && !chain.empty())
                {
                    bool shadowed = false;
                    if (auto hits = potential_names.find(chain.front());
                        hits != potential_names.end())
                    {
                        for (auto r : hits->second)
                        {
                            if (r.begin < c.range.begin)
                            {
                                shadowed = true;
                                break;
                            }
                        }
                    }
                    if (!shadowed)
                    {
                        auto found = qualified_lookup(
                            f.scope,
                            chain,
                            start + 1,
                            absolute
                        );
                        if (found.status == Status::Valid
                            && !found.symbols.empty())
                        {
                            auto& first = scopes_.get(found.symbols[0]);
                            name        = first.kind;
                            named       = true;
                            has_scope   = bool(first.member_scope);
                            if (!has_scope && first.kind == NameKind::Type
                                && first.type)
                            {
                                auto uk =
                                    types_.get(types_.unqualify(first.type))
                                        .kind;
                                has_scope =
                                    (uk == TypeKind::Record
                                     || uk == TypeKind::Enum
                                     || uk == TypeKind::Dependent);
                            }
                            for (auto id : found.symbols)
                            {
                                if (scopes_.get(id).kind != first.kind)
                                {
                                    named = false;
                                }
                            }
                            if (!named
                                && std::ranges::all_of(
                                    found.symbols,
                                    [&](auto id)
                                    {
                                        auto& d = scopes_.get(id);
                                        return d.kind == NameKind::Function
                                               || (d.kind == NameKind::Template
                                                   && d.function_template);
                                    }
                                ))
                            {
                                name      = template_id ? NameKind::Template
                                                        : NameKind::Function;
                                named     = true;
                                has_scope = false;
                            }
                        }
                    }
                }
                // `typename X::Y` explicitly asserts TypeName for dependent
                // qualified names.
                if (!named && kind == cfg::Predicate::TypeName
                    && q != tokens.begin()
                    && std::prev(q)->token == Token::KwTypename)
                {
                    name      = NameKind::Type;
                    named     = true;
                    has_scope = true;
                }
                // `x.template f<T>`, `x->template f<T>`, `X::template f<T>`
                // explicitly asserts TemplateName.
                bool explicit_member_template = false;
                if (!named && q != tokens.end() && q - tokens.begin() >= 2
                    && std::prev(q)->token == Token::KwTemplate
                    && (std::prev(q, 2)->token == Token::Dot
                        || std::prev(q, 2)->token == Token::Arrow
                        || std::prev(q, 2)->token == Token::ScopeResolution))
                {
                    name  = NameKind::Template;
                    named = true;
                    explicit_member_template =
                        (std::prev(q, 2)->token == Token::Dot
                         || std::prev(q, 2)->token == Token::Arrow);
                }
                if (named)
                {
                    bool function_template_name =
                        own_function_name || explicit_member_template
                        || (chain.size() == 1 && any_class_body != tokens.end()
                            && q != tokens.end() && q > any_class_body
                            && class_method_names.contains(decoded)
                            && !class_type_names.contains(decoded));
                    if (!function_template_name && !variable_template_name
                        && name == NameKind::Template && !chain.empty())
                    {
                        auto found = qualified_lookup(
                            f.scope,
                            chain,
                            start + 1,
                            absolute
                        );
                        if (found.status == Status::Valid
                            && !found.symbols.empty())
                        {
                            function_template_name = std::ranges::all_of(
                                found.symbols,
                                [&](auto id)
                                {
                                    return scopes_.get(id).function_template
                                           || function_templates_.contains(id)
                                           || ast_function_templates_.contains(
                                               id
                                           );
                                }
                            );
                            variable_template_name = std::ranges::all_of(
                                found.symbols,
                                [&](auto id)
                                {
                                    return variable_templates_.contains(id);
                                }
                            );
                        }
                    }
                    bool value = false, known = true;
                    switch (kind)
                    {
                        case cfg::Predicate::TypeName:
                            value =
                                name == NameKind::Type
                                || (name == NameKind::Template && template_id
                                    && !function_template_name
                                    && !variable_template_name);
                            break;
                        case cfg::Predicate::TemplateName:
                            value = name == NameKind::Template
                                    || name == NameKind::Concept;
                            break;
                        case cfg::Predicate::TypeTemplateName:
                            value = name == NameKind::Template
                                    && !function_template_name
                                    && !variable_template_name;
                            break;
                        case cfg::Predicate::NamespaceName:
                            value = name == NameKind::Namespace;
                            break;
                        case cfg::Predicate::ScopeName:
                            value = has_scope;
                            break;
                        case cfg::Predicate::ConceptName:
                            value = name == NameKind::Concept;
                            break;
                        case cfg::Predicate::ValueName:
                            value = name == NameKind::Variable
                                    || name == NameKind::Function
                                    || name == NameKind::Enumerator
                                    || function_template_name
                                    || ((name == NameKind::Concept
                                         || variable_template_name)
                                        && template_id);
                            break;
                        default:
                            known = false;
                            break;
                    }
                    if (known)
                    {
                        evidence = value ? pg::Evidence::Proven
                                         : pg::Evidence::Refuted;
                    }
                }
            }
            if (kind == cfg::Predicate::NoTypeFunction && pos != tokens.end())
            {
                auto q = pos;
                while (q != tokens.end())
                {
                    if (q->token == Token::KwExplicit)
                    {
                        ++q;
                        if (q != tokens.end() && q->token == Token::LeftParen)
                        {
                            ++q;
                            int pd = 1;
                            while (q != tokens.end() && pd > 0)
                            {
                                if (q->token == Token::LeftParen)
                                {
                                    ++pd;
                                }
                                else if (q->token == Token::RightParen)
                                {
                                    --pd;
                                }
                                ++q;
                            }
                        }
                        continue;
                    }
                    if (q->token == Token::KwConstexpr
                        || q->token == Token::KwConsteval
                        || q->token == Token::KwInline
                        || q->token == Token::KwVirtual
                        || q->token == Token::KwFriend)
                    {
                        ++q;
                        continue;
                    }
                    if (q->token == Token::LeftBracket
                        && std::next(q) != tokens.end()
                        && std::next(q)->token == Token::LeftBracket)
                    {
                        // Skip C++ attribute `[[...]]`
                        q += 2;
                        int bd = 2;
                        while (q != tokens.end() && bd > 0)
                        {
                            if (q->token == Token::LeftBracket)
                            {
                                ++bd;
                            }
                            else if (q->token == Token::RightBracket)
                            {
                                --bd;
                            }
                            ++q;
                        }
                        continue;
                    }
                    break;
                }
                if (q != tokens.end() && source.copy(q->range) == "~")
                {
                    ++q;
                }
                if (q != tokens.end() && std::next(q) != tokens.end()
                    && ((q->token == Token::Identifier
                         && std::next(q)->token == Token::LeftParen)
                        || q->token == Token::KwOperator))
                {
                    std::size_t depth = 0;
                    auto        lb    = pos;
                    while (lb != tokens.begin())
                    {
                        --lb;
                        if (lb->token == Token::RightBrace)
                        {
                            ++depth;
                        }
                        else if (lb->token == Token::LeftBrace)
                        {
                            if (!depth)
                            {
                                break;
                            }
                            --depth;
                        }
                    }
                    if (lb != pos && lb->token == Token::LeftBrace)
                    {
                        // Walk back past optional base-clause / final /
                        // template-args to find `struct`/`class` Name
                        std::string encl_cls;
                        auto        h = lb;
                        while (h != tokens.begin())
                        {
                            --h;
                            if (h->token == Token::Semicolon
                                || h->token == Token::RightBrace
                                || h->token == Token::LeftBrace)
                            {
                                break;
                            }
                            if ((h->token == Token::KwStruct
                                 || h->token == Token::KwClass
                                 || h->token == Token::KwUnion))
                            {
                                auto Index = SkipAttributes(
                                    std::size_t(h - tokens.begin()) + 1
                                );
                                if (Index >= tokens.size()
                                    || tokens[Index].token != Token::Identifier)
                                    continue;
                                encl_cls = source.copy(tokens[Index].range);
                                break;
                            }
                        }
                        if (!encl_cls.empty())
                        {
                            if (q->token == Token::KwOperator
                                || source.copy(q->range) == encl_cls)
                            {
                                evidence = pg::Evidence::Proven;
                            }
                            else
                            {
                                evidence = pg::Evidence::Refuted;
                            }
                        }
                    }
                }
                if (evidence == pg::Evidence::Unknown && q != tokens.end())
                {
                    auto        r = q;
                    std::string last_qual;
                    bool        saw_sr = false;
                    if (r->token == Token::ScopeResolution)
                    {
                        ++r;
                    }
                    while (r != tokens.end() && r->token == Token::Identifier)
                    {
                        auto cur = std::next(r);
                        if (cur != tokens.end() && cur->token == Token::Less)
                        {
                            int ang = 1;
                            ++cur;
                            while (cur != tokens.end() && ang > 0)
                            {
                                if (cur->token == Token::Less)
                                {
                                    ++ang;
                                }
                                else if (cur->token == Token::Greater)
                                {
                                    --ang;
                                }
                                else if (cur->token == Token::ShiftRight)
                                {
                                    ang = std::max(0, ang - 2);
                                }
                                ++cur;
                            }
                        }
                        if (cur != tokens.end()
                            && cur->token == Token::ScopeResolution)
                        {
                            last_qual = source.copy(r->range);
                            saw_sr    = true;
                            r         = std::next(cur);
                            continue;
                        }
                        break;
                    }
                    if (saw_sr && !last_qual.empty() && r != tokens.end())
                    {
                        if (r->token == Token::Identifier
                            && std::next(r) != tokens.end()
                            && std::next(r)->token == Token::LeftParen
                            && source.copy(r->range) == last_qual)
                        {
                            evidence = pg::Evidence::Proven;
                        }
                        else if (
                            source.copy(r->range) == "~"
                            && std::next(r) != tokens.end()
                            && std::next(r, 2) != tokens.end()
                            && std::next(r, 2)->token == Token::LeftParen
                            && source.copy(std::next(r)->range) == last_qual
                        )
                        {
                            evidence = pg::Evidence::Proven;
                        }
                        else if (
                            r->token == Token::KwOperator
                            && std::next(r) != tokens.end()
                        )
                        {
                            auto nt = std::next(r)->token;
                            if (nt == Token::Identifier || parser::IsBuiltin(nt)
                                || nt == Token::KwConst
                                || nt == Token::KwVolatile)
                            {
                                evidence = pg::Evidence::Proven;
                            }
                            else
                            {
                                evidence = pg::Evidence::Refuted;
                            }
                        }
                        else
                        {
                            evidence = pg::Evidence::Refuted;
                        }
                    }
                }
            }
            if (kind == cfg::Predicate::TypeName && pos != tokens.begin()
                && pos != tokens.end() && std::next(pos) != tokens.end()
                && source.copy(std::prev(pos)->range) == "~"
                && std::next(pos)->token == Token::LeftParen)
            {
                std::size_t depth = 0;
                auto        lb    = pos;
                while (lb != tokens.begin())
                {
                    --lb;
                    if (lb->token == Token::RightBrace)
                    {
                        ++depth;
                    }
                    else if (lb->token == Token::LeftBrace)
                    {
                        if (!depth)
                        {
                            break;
                        }
                        --depth;
                    }
                }
                if (lb != pos && lb->token == Token::LeftBrace)
                {
                    auto h = lb;
                    while (h != tokens.begin())
                    {
                        --h;
                        if (h->token == Token::Semicolon
                            || h->token == Token::RightBrace
                            || h->token == Token::LeftBrace)
                        {
                            break;
                        }
                        if ((h->token == Token::KwStruct
                             || h->token == Token::KwClass
                             || h->token == Token::KwUnion)
                            && std::next(h) != tokens.end()
                            && std::next(h)->token == Token::Identifier)
                        {
                            if (source.copy(std::next(h)->range)
                                == source.copy(pos->range))
                            {
                                evidence = pg::Evidence::Proven;
                            }
                            break;
                        }
                    }
                }
            }
            if (guide_region && kind == cfg::Predicate::NoTypeFunction)
            {
                evidence = pg::Evidence::Refuted;
            }
            any |= evidence != pg::Evidence::Unknown;
            facts.push_back(evidence);
        }
        // sizeof(T) may be an expression or a type-id. An established
        // type fact covering the complete operand (including a template-id),
        // or the last name of a bare qualified name, selects the type form.
        std::vector<pg::Selection> choices;
        auto                       conditions = it->forest->conditions();
        auto                       nodes      = it->forest->nodes();
        // [temp.names]: a uniquely established variable-template name
        // followed by '<' cannot be the bare value operand of a comparison.
        // Only use the declaration-free initializer shape established above.
        // Refute the bare primary-expression alternative, rather than
        // only a relational prefix: it can also be embedded as the RHS
        // of an additive expression. Completed template-ids stay viable.
        std::vector<pg::Selection> refuted;
        // A global scope specifier alone cannot designate the class of a
        // pointer-to-member ([dcl.mptr]). Exclude this impossible
        // interpretation in all regions, retaining ::C::*.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("ptr-operator"))
            {
                continue;
            }
            auto q = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (q == tokens.end() || tokens.end() - q < 2
                || q->token != Token::ScopeResolution
                || q[1].token != Token::Star
                || q[1].range.end() > node.range.end())
            {
                continue;
            }
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                refuted.push_back({j, a});
            }
        }
        // Universal [temp.names] disambiguation: any proven TemplateName
        // (class/alias/variable/function template or concept) followed
        // immediately by '<' cannot be a bare primary-expression (relational
        // LHS).
        {
            std::set<ast::ByteOffset> proven_template_ends;
            for (std::size_t ci = 0; ci < conditions.size(); ++ci)
            {
                if (conditions[ci].kind != cfg::Predicate::TemplateName
                    || facts[ci] != pg::Evidence::Proven)
                {
                    continue;
                }
                auto q = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    conditions[ci].range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (q != tokens.end() && q->token == Token::Less)
                {
                    proven_template_ends.insert(conditions[ci].range.end());
                }
            }
            if (!proven_template_ends.empty())
            {
                for (pg::Index j = 0; j < nodes.size(); ++j)
                {
                    auto& node = nodes[j];
                    if (node.kind != pg::ForestKind::Symbol
                        || node.symbol != grammar_symbol("primary-expression"))
                    {
                        continue;
                    }
                    if (!proven_template_ends.contains(node.range.end()))
                    {
                        continue;
                    }
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 1
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("id-expression"))
                        {
                            refuted.push_back({j, a});
                        }
                    }
                }
            }
        }
        if (variable_initializer != tokens.end())
        {
            std::set<ast::ByteOffset>                  template_operands;
            std::map<ast::ByteOffset, ast::ByteOffset> template_closes;
            std::size_t                                angle_work = 0;
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                auto c = conditions[i];
                if (c.kind != cfg::Predicate::TemplateName
                    || facts[i] != pg::Evidence::Proven)
                {
                    continue;
                }
                auto q = std::lower_bound(
                    variable_initializer,
                    tokens.end(),
                    c.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (q == tokens.end() || q->range != c.range
                    || q->token != Token::Identifier
                    || std::next(q) == tokens.end()
                    || std::next(q)->token != Token::Less
                    || (q != tokens.begin()
                        && std::prev(q)->token == Token::ScopeResolution))
                {
                    continue;
                }
                auto name = decode(source.copy(c.range));
                if (!name || *name == variable_name
                    || simple_variable_parameters.contains(*name))
                {
                    continue;
                }
                auto found = lookup(f.scope, *name, start + 1);
                if (found.status != Status::Valid || found.symbols.size() != 1
                    || !variable_templates_.contains(found.symbols.front()))
                {
                    continue;
                }
                if (!template_operands.insert(c.range.begin).second)
                {
                    continue;
                }
                // First non-nested '>' closes the argument list. Establish
                // only flat angle lists; nested angle lists and split '>>'
                // require a more general delimiter proof. Parenthesized
                // comparisons and shifts remain legal argument expressions.
                unsigned depth = 0;
                for (auto t = q + 2; t != tokens.end(); ++t)
                {
                    if (angle_work >= opt_.max_region_nodes)
                    {
                        break;
                    }
                    ++angle_work;
                    if (t->token == Token::LeftParen)
                    {
                        ++depth;
                        continue;
                    }
                    if (t->token == Token::RightParen)
                    {
                        if (!depth)
                        {
                            break;
                        }
                        --depth;
                        continue;
                    }
                    if (t->token == Token::SpliceBegin
                        || t->token == Token::SpliceEnd
                        || t->token == Token::LeftBracket
                        || t->token == Token::RightBracket
                        || t->token == Token::LeftBrace
                        || t->token == Token::RightBrace
                        || t->token == Token::Semicolon)
                    {
                        break;
                    }
                    if (depth)
                    {
                        continue;
                    }
                    if (t->token == Token::Less
                        || t->token == Token::ShiftRight)
                    {
                        break;
                    }
                    if (t->token == Token::Greater)
                    {
                        if (t->range.length == 1
                            && std::prev(t)->range.end() <= t->range.begin
                            && (std::next(t) == tokens.end()
                                || std::next(t)->range.begin >= t->range.end()))
                        {
                            template_closes.emplace(
                                c.range.begin,
                                t->range.end()
                            );
                        }
                        break;
                    }
                }
            }
            if (!template_operands.empty())
            {
                for (pg::Index j = 0; j < nodes.size(); ++j)
                {
                    auto& node = nodes[j];
                    if (!template_operands.contains(node.range.begin))
                    {
                        continue;
                    }
                    if (node.kind == pg::ForestKind::Symbol
                        && node.symbol == grammar_symbol("simple-template-id"))
                    {
                        auto close = template_closes.find(node.range.begin);
                        if (close != template_closes.end()
                            && node.range.end() > close->second)
                        {
                            for (auto a = node.first; a != pg::none;
                                 a      = it->forest->alternative(a).next)
                            {
                                refuted.push_back({j, a});
                            }
                        }
                        continue;
                    }
                    if (node.kind != pg::ForestKind::Symbol
                        || node.symbol != grammar_symbol("primary-expression"))
                    {
                        continue;
                    }
                    auto q = std::lower_bound(
                        variable_initializer,
                        tokens.end(),
                        node.range.begin,
                        [](auto& t, auto b)
                        {
                            return t.range.begin < b;
                        }
                    );
                    if (q == tokens.end() || q->range != node.range)
                    {
                        continue;
                    }
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 1
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("id-expression"))
                        {
                            refuted.push_back({j, a});
                        }
                    }
                }
            }
        }
        // A proven template-name followed by a flat <^^operand> must not
        // be treated as the left operand of a relational expression. Limit
        // this rule to declaration-free assertions and a single reflection
        // token operand, avoiding nested angle lists and shadowing.
        std::set<ast::ByteOffset> direct_meta_template_names;
        if (trim(prefix).starts_with("static_assert")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && std::ranges::none_of(
                tokens,
                [](auto& t)
                {
                    return t.token == Token::KwTemplate
                           || t.token == Token::LeftBrace
                           || t.token == Token::RightBrace
                           || t.token == Token::KwClass
                           || t.token == Token::KwStruct
                           || t.token == Token::KwEnum
                           || t.token == Token::KwUnion
                           || t.token == Token::KwUsing
                           || t.token == Token::KwTypedef;
                }
            ))
        {
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                auto c = conditions[i];
                if (c.kind != cfg::Predicate::TemplateName
                    || facts[i] != pg::Evidence::Proven)
                {
                    continue;
                }
                auto q = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    c.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (q == tokens.end() || q->range != c.range
                    || tokens.end() - q < 5 || q->token != Token::Identifier
                    || q[1].token != Token::Less || q[2].token != Token::Reflect
                    || q[4].token != Token::Greater || q[4].range.length != 1
                    || (q != tokens.begin()
                        && std::prev(q)->token == Token::ScopeResolution))
                {
                    continue;
                }
                auto name = decode(source.copy(q->range));
                if (!name)
                {
                    continue;
                }
                auto found = lookup(f.scope, *name, start + 1);
                if (found.status != Status::Valid || found.symbols.size() != 1)
                {
                    continue;
                }
                auto sym = found.symbols.front();
                if (!function_templates_.contains(sym)
                    && !record_templates_.contains(sym))
                {
                    continue;
                }
                direct_meta_template_names.insert(q->range.begin);
            }
            for (pg::Index j = 0; j < nodes.size(); ++j)
            {
                auto& node = nodes[j];
                if (node.kind != pg::ForestKind::Symbol)
                {
                    continue;
                }
                auto q = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (q == tokens.end())
                {
                    continue;
                }
                if (node.symbol == grammar_symbol("primary-expression")
                    && q->range == node.range
                    && direct_meta_template_names.contains(q->range.begin))
                {
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 1
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("id-expression"))
                        {
                            refuted.push_back({j, a});
                        }
                    }
                }
                else if (
                    node.symbol == grammar_symbol("reflect-expression")
                    && q->token == Token::Reflect && tokens.end() - q >= 2
                    && direct_meta_template_names.contains(q[1].range.begin)
                    && node.range.end() == q[1].range.end()
                )
                {
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        refuted.push_back({j, a});
                    }
                }
            }
        }
        // A complete, proved class template-id is a reflected type. Build
        // exact source spans from the TypeName evidence, preserving ordinary
        // name reflection elsewhere. Only consider declaration-free regions
        // and flat, non-overlapping argument lists with a single closing '>'.
        using OffsetPair = std::pair<ast::ByteOffset, ast::ByteOffset>;
        std::set<OffsetPair> reflected_class_types, short_class_reflections,
            bare_class_names;
        bool class_reflect_assertion =
            trim(prefix).starts_with("static_assert")
            && !it->forest->contains("lambda-expression")
            && !it->forest->contains("requires-expression")
            && std::ranges::none_of(
                tokens,
                [](auto& t)
                {
                    return t.token == Token::KwTemplate
                           || t.token == Token::KwClass
                           || t.token == Token::KwStruct
                           || t.token == Token::KwEnum
                           || t.token == Token::KwUnion
                           || t.token == Token::KwUsing
                           || t.token == Token::KwTypedef;
                }
            );
        bool class_reflect_initializer =
            tokens.size() >= 9 && tokens[0].token == Token::KwConstexpr
            && tokens[1].token == Token::KwAuto
            && tokens[2].token == Token::Identifier
            && tokens[3].token == Token::Assign
            && tokens[4].token == Token::Reflect
            && tokens.back().token == Token::Semicolon;
        std::size_t reflect_work = 0;
        if (class_reflect_assertion || class_reflect_initializer)
        {
            for (std::size_t ci = 0; ci < conditions.size(); ++ci)
            {
                auto c = conditions[ci];
                if (c.kind != cfg::Predicate::TypeName
                    || facts[ci] != pg::Evidence::Proven)
                {
                    continue;
                }
                auto q = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    c.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (q == tokens.end() || q->range.begin != c.range.begin
                    || q->token != Token::Identifier || q == tokens.begin()
                    || tokens.end() - q < 3 || q[1].token != Token::Less)
                {
                    continue;
                }
                auto close = q + 2;
                bool flat  = true;
                for (; close != tokens.end() && close->token != Token::Greater;
                     ++close)
                {
                    if (reflect_work >= opt_.max_region_nodes)
                    {
                        flat = false;
                        break;
                    }
                    ++reflect_work;
                    switch (close->token)
                    {
                        case Token::Less:
                        case Token::ShiftRight:
                        case Token::ShiftLeft:
                        case Token::LeftParen:
                        case Token::RightParen:
                        case Token::LeftBracket:
                        case Token::RightBracket:
                        case Token::LeftBrace:
                        case Token::RightBrace:
                        case Token::SpliceBegin:
                        case Token::SpliceEnd:
                        case Token::Semicolon:
                        case Token::KwTemplate:
                        case Token::KwClass:
                        case Token::KwStruct:
                        case Token::KwEnum:
                        case Token::KwUnion:
                        case Token::KwUsing:
                        case Token::KwTypedef:
                            flat = false;
                            break;
                        default:
                            break;
                    }
                    if (!flat
                        || std::prev(close)->range.end() > close->range.begin)
                    {
                        flat = false;
                        break;
                    }
                }
                if (!flat || close == tokens.end() || close->range.length != 1
                    || close->range.end() != c.range.end()
                    || std::prev(close)->range.end() > close->range.begin
                    || (std::next(close) != tokens.end()
                        && std::next(close)->range.begin < close->range.end()))
                {
                    continue;
                }
                auto first = q;
                while (first - tokens.begin() >= 2
                       && std::prev(first)->token == Token::ScopeResolution
                       && std::prev(first, 2)->token == Token::Identifier)
                {
                    first -= 2;
                }
                bool absolute =
                    first != tokens.begin()
                    && std::prev(first)->token == Token::ScopeResolution;
                if (absolute)
                {
                    --first;
                }
                if (first == tokens.begin()
                    || std::prev(first)->token != Token::Reflect)
                {
                    continue;
                }
                if (!class_reflect_assertion)
                {
                    if (first != tokens.begin() + 5
                        || std::next(close) != std::prev(tokens.end()))
                    {
                        continue;
                    }
                    if (!absolute
                        && source.copy((first)->range)
                               == source.copy(tokens[2].range))
                    {
                        continue;
                    }
                }
                std::vector<std::string> names;
                bool                     valid = true;
                for (auto n = absolute ? first + 1 : first; n <= q; n += 2)
                {
                    auto name = decode(source.copy(n->range));
                    if (!name)
                    {
                        valid = false;
                        break;
                    }
                    names.push_back(std::move(*name));
                }
                if (!valid)
                {
                    continue;
                }
                auto found =
                    qualified_lookup(f.scope, names, start + 1, absolute);
                if (found.status != Status::Valid || found.symbols.size() != 1
                    || (!record_templates_.contains(found.symbols.front())
                        && !ast_class_templates_.contains(
                            found.symbols.front()
                        )))
                {
                    continue;
                }
                auto begin = std::prev(first)->range.begin;
                reflected_class_types.emplace(begin, close->range.end());
                short_class_reflections.emplace(begin, q->range.end());
                bare_class_names.emplace(first->range.begin, q->range.end());
            }
        }
        if (!reflected_class_types.empty())
        {
            for (pg::Index j = 0; j < nodes.size(); ++j)
            {
                auto& node = nodes[j];
                if (node.kind != pg::ForestKind::Symbol)
                {
                    continue;
                }
                OffsetPair span{node.range.begin, node.range.end()};
                if (node.symbol == grammar_symbol("reflect-expression"))
                {
                    if (short_class_reflections.contains(span))
                    {
                        for (auto a = node.first; a != pg::none;
                             a      = it->forest->alternative(a).next)
                        {
                            refuted.push_back({j, a});
                        }
                        continue;
                    }
                    if (!reflected_class_types.contains(span))
                    {
                        continue;
                    }
                    bool type_form = false;
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 2
                            && cfg::rhs[rule.offset + 1]
                                   == grammar_symbol("type-id"))
                        {
                            type_form = true;
                        }
                    }
                    if (!type_form)
                    {
                        continue;
                    }
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 2
                            && cfg::rhs[rule.offset + 1]
                                   == grammar_symbol("id-expression"))
                        {
                            refuted.push_back({j, a});
                        }
                    }
                }
                else if (
                    node.symbol == grammar_symbol("primary-expression")
                    && bare_class_names.contains(span)
                )
                {
                    for (auto a = node.first; a != pg::none;
                         a      = it->forest->alternative(a).next)
                    {
                        auto rule = cfg::rules[it->forest->alternative(a).rule];
                        if (rule.size == 1
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("id-expression"))
                        {
                            refuted.push_back({j, a});
                        }
                    }
                }
            }
        }
        // [dcl.type.splice]: a bare splice in an expression is not a
        // type specifier. Resolve only the exact call/conversion overlap;
        // an explicit typename remains a functional conversion.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("postfix-expression")
                || node.count != 2)
            {
                continue;
            }
            auto first = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (first == tokens.end() || first->token != Token::SpliceBegin)
            {
                continue;
            }
            pg::Index call       = pg::none;
            bool      conversion = false;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size != 1)
                {
                    continue;
                }
                auto sub = cfg::rhs[rule.offset];
                if (sub == grammar_symbol("function-call-expression"))
                {
                    call = a;
                }
                else if (sub == grammar_symbol("type-conversion-expression"))
                {
                    conversion = true;
                }
            }
            if (call != pg::none && conversion)
            {
                choices.push_back({j, call});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("postfix-expression")
                || node.count != 2)
            {
                continue;
            }
            pg::Index conv = pg::none, fcall = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size != 1)
                {
                    continue;
                }
                auto sub = cfg::rhs[rule.offset];
                if (sub == grammar_symbol("type-conversion-expression"))
                {
                    conv = a;
                }
                else if (sub == grammar_symbol("function-call-expression"))
                {
                    fcall = a;
                }
            }
            if (conv == pg::none || fcall == pg::none)
            {
                continue;
            }
            auto ft = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto en = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto outer_lp = en;
            {
                int ang = 0;
                for (auto qt = ft; qt != en; ++qt)
                {
                    if (qt->token == Token::Less)
                    {
                        ++ang;
                    }
                    else if (qt->token == Token::Greater && ang)
                    {
                        --ang;
                    }
                    else if (qt->token == Token::ShiftRight && ang >= 2)
                    {
                        ang -= 2;
                    }
                    else if (qt->token == Token::LeftParen && ang == 0)
                    {
                        outer_lp = qt;
                        break;
                    }
                }
            }
            bool proven_type = false, refuted_type = false, proven_val = false;
            if (outer_lp != en)
            {
                for (std::size_t i = 0; i < conditions.size(); ++i)
                {
                    if (conditions[i].range.begin < node.range.begin
                        || conditions[i].range.end() != outer_lp->range.begin)
                    {
                        continue;
                    }
                    if (conditions[i].kind == cfg::Predicate::TypeName)
                    {
                        if (facts[i] == pg::Evidence::Proven)
                        {
                            proven_type = true;
                        }
                        else if (facts[i] == pg::Evidence::Refuted)
                        {
                            refuted_type = true;
                        }
                    }
                    else if (
                        (conditions[i].kind == cfg::Predicate::ValueName
                         || conditions[i].kind == cfg::Predicate::TemplateName)
                        && facts[i] == pg::Evidence::Proven
                    )
                    {
                        proven_val = true;
                    }
                }
            }
            if (proven_type)
            {
                choices.push_back({j, conv});
            }
            else if (refuted_type || proven_val)
            {
                choices.push_back({j, fcall});
            }
            else
            {
                bool abs_q = (ft != en && ft->token == Token::ScopeResolution);
                auto qt    = abs_q ? std::next(ft) : ft;
                std::vector<std::string> qchain;
                while (qt != en && qt->token == Token::Identifier)
                {
                    if (auto nm = decode(source.copy(qt->range)))
                    {
                        qchain.push_back(*nm);
                    }
                    else
                    {
                        qchain.clear();
                        break;
                    }
                    ++qt;
                    if (qt != en && qt->token == Token::ScopeResolution)
                    {
                        ++qt;
                        continue;
                    }
                    break;
                }
                if (!qchain.empty() && qt != en
                    && qt->token == Token::LeftParen)
                {
                    bool is_type = false, is_val = false;
                    if (!abs_q && qchain.size() == 1
                        && (has_region_type_param(qchain[0], ft->range.begin)
                            || class_type_names.contains(qchain[0])
                            || local_type_aliases.contains(qchain[0])))
                    {
                        is_type = true;
                    }
                    if (!is_type)
                    {
                        auto fnd =
                            qualified_lookup(f.scope, qchain, start + 1, abs_q);
                        if (fnd.status == Status::Valid && !fnd.symbols.empty())
                        {
                            auto dk = scopes_.get(fnd.symbols.front()).kind;
                            if (dk == NameKind::Type
                                || (dk == NameKind::Template
                                    && !scopes_.get(fnd.symbols.front())
                                            .function_template))
                            {
                                is_type = true;
                            }
                            else
                            {
                                is_val = true;
                            }
                        }
                        else if (is_enclosing_self_call(qchain, abs_q))
                        {
                            is_val = true;
                        }
                    }
                    if (is_type)
                    {
                        choices.push_back({j, conv});
                    }
                    else if (
                        is_val || (!abs_q && qchain.size() == 1)
                        || (qchain.size() >= 2
                            && ft->token != Token::KwTypename)
                    )
                    {
                        choices.push_back({j, fcall});
                    }
                }
                else if (ft != en && ft->token != Token::KwTypename)
                {
                    // Dependent qualified call like `numeric_limits<T>::max()`
                    // (not a type without leading `typename`)
                    bool has_lt = false, has_scope_res = false, has_lp = false;
                    for (auto pt = ft; pt != en; ++pt)
                    {
                        if (pt->token == Token::LeftParen)
                        {
                            has_lp = true;
                            break;
                        }
                        if (pt->token == Token::Less)
                        {
                            has_lt = true;
                        }
                        if (pt->token == Token::ScopeResolution)
                        {
                            has_scope_res = true;
                        }
                    }
                    if (has_lt && has_scope_res && has_lp)
                    {
                        choices.push_back({j, fcall});
                    }
                }
            }
        }
        // Disambiguate `statement` (`expression-statement` vs
        // `declaration-statement`) for `fn(arg);` / `ns::fn(arg);`
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("statement") || node.count != 2)
            {
                continue;
            }
            pg::Index est = pg::none, dst = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 1)
                {
                    auto sub = cfg::rhs[rule.offset];
                    if (sub == grammar_symbol("expression-statement"))
                    {
                        est = a;
                    }
                    else if (sub == grammar_symbol("declaration-statement"))
                    {
                        dst = a;
                    }
                }
                else if (
                    rule.size == 2
                    && cfg::rhs[rule.offset + 1]
                           == grammar_symbol("expression-statement")
                )
                {
                    est = a;
                }
            }
            if (est == pg::none || dst == pg::none)
            {
                continue;
            }
            auto ft = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto en = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (ft == en)
            {
                continue;
            }
            bool abs_st = (ft->token == Token::ScopeResolution);
            auto qt     = abs_st ? std::next(ft) : ft;
            std::vector<std::string> st_chain;
            bool                     saw_template_args        = false;
            bool                     saw_scope_after_template = false;
            while (qt != en && qt->token == Token::Identifier)
            {
                if (auto nm = decode(source.copy(qt->range)))
                {
                    if (!saw_template_args)
                    {
                        st_chain.push_back(*nm);
                    }
                }
                else
                {
                    st_chain.clear();
                    saw_template_args = false;
                    break;
                }
                ++qt;
                if (qt != en && qt->token == Token::Less)
                {
                    saw_template_args = true;
                    int ang           = 1;
                    ++qt;
                    while (qt != en && ang > 0)
                    {
                        if (qt->token == Token::Less)
                        {
                            ++ang;
                        }
                        else if (qt->token == Token::Greater)
                        {
                            --ang;
                        }
                        else if (qt->token == Token::ShiftRight)
                        {
                            ang = ang >= 2 ? ang - 2 : 0;
                        }
                        ++qt;
                    }
                    if (ang != 0)
                    {
                        st_chain.clear();
                        saw_template_args = false;
                        break;
                    }
                }
                if (qt != en && qt->token == Token::ScopeResolution)
                {
                    if (saw_template_args)
                    {
                        saw_scope_after_template = true;
                    }
                    ++qt;
                    continue;
                }
                break;
            }
            if (!st_chain.empty() && qt != en
                && (qt->token == Token::LeftParen
                    || qt->token == Token::LeftBracket))
            {
                if (!saw_template_args)
                {
                    bool is_type = false;
                    if (!abs_st && st_chain.size() == 1
                        && (has_region_type_param(st_chain[0], ft->range.begin)
                            || class_type_names.contains(st_chain[0])
                            || local_type_aliases.contains(st_chain[0])))
                    {
                        is_type = true;
                    }
                    if (!is_type)
                    {
                        auto fnd = qualified_lookup(
                            f.scope,
                            st_chain,
                            start + 1,
                            abs_st
                        );
                        if (fnd.status == Status::Valid
                            && fnd.symbols.size() == 1)
                        {
                            auto dk = scopes_.get(fnd.symbols.front()).kind;
                            if (dk == NameKind::Type
                                || (dk == NameKind::Template
                                    && !scopes_.get(fnd.symbols.front())
                                            .function_template))
                            {
                                is_type = true;
                            }
                        }
                    }
                    if (!is_type)
                    {
                        choices.push_back({j, est});
                    }
                }
                else if (
                    saw_scope_after_template && ft->token != Token::KwTypename
                )
                {
                    bool single_ident_paren = false;
                    if (qt->token == Token::LeftParen)
                    {
                        auto        inner     = std::next(qt);
                        int         pd        = 1;
                        std::size_t tok_cnt   = 0;
                        bool        all_ident = true;
                        for (; inner != en && pd > 0; ++inner)
                        {
                            if (inner->token == Token::LeftParen)
                            {
                                ++pd;
                            }
                            else if (inner->token == Token::RightParen)
                            {
                                if (--pd == 0)
                                {
                                    break;
                                }
                            }
                            else if (pd == 1)
                            {
                                ++tok_cnt;
                                if (inner->token != Token::Identifier)
                                {
                                    all_ident = false;
                                }
                            }
                        }
                        if (pd == 0 && tok_cnt == 1 && all_ident && inner != en
                            && std::next(inner) != en
                            && std::next(inner)->token == Token::Semicolon)
                        {
                            single_ident_paren = true;
                        }
                    }
                    if (!region_type_params.empty()
                        || qt->token == Token::LeftBracket
                        || !single_ident_paren)
                    {
                        choices.push_back({j, est});
                    }
                }
            }
        }
        // Disambiguate `init-declarator` (`declarator initializer` vs function
        // declarator) for `Type var(arg);`
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("init-declarator")
                || node.count != 2)
            {
                continue;
            }
            pg::Index init_alt = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 2
                    && cfg::rhs[rule.offset + 1] == grammar_symbol("initializer"))
                {
                    init_alt = a;
                    break;
                }
            }
            if (init_alt == pg::none)
            {
                continue;
            }
            auto ft = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto en = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto lp = ft;
            while (lp != en && lp->token != Token::LeftParen)
            {
                ++lp;
            }
            if (lp != en && std::next(lp) != en
                && std::next(lp)->token == Token::Identifier
                && std::next(lp, 2) != en
                && std::next(lp, 2)->token == Token::RightParen)
            {
                if (auto nm = decode(source.copy(std::next(lp)->range)))
                {
                    bool is_type =
                        has_region_type_param(*nm, std::next(lp)->range.begin)
                        || class_type_names.contains(*nm)
                        || local_type_aliases.contains(*nm);
                    if (!is_type)
                    {
                        auto rn = region_names.find(*nm);
                        if (rn != region_names.end()
                            && rn->second.first == NameKind::Type)
                        {
                            is_type = true;
                        }
                    }
                    if (!is_type)
                    {
                        for (std::size_t ci = 0; ci < conditions.size(); ++ci)
                        {
                            if (conditions[ci].kind == cfg::Predicate::TypeName
                                && facts[ci] == pg::Evidence::Proven
                                && conditions[ci].range.begin
                                       == std::next(lp)->range.begin)
                            {
                                is_type = true;
                                break;
                            }
                        }
                    }
                    if (!is_type)
                    {
                        auto fnd = lookup(f.scope, *nm, start + 1);
                        if (fnd.status == Status::Valid
                            && fnd.symbols.size() == 1)
                        {
                            auto dk = scopes_.get(fnd.symbols.front()).kind;
                            if (dk == NameKind::Type
                                || (dk == NameKind::Template
                                    && !scopes_.get(fnd.symbols.front())
                                            .function_template))
                            {
                                is_type = true;
                            }
                        }
                    }
                    if (!is_type)
                    {
                        choices.push_back({j, init_alt});
                    }
                }
            }
        }

        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("reflect-expression")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - ts < 2 || ts->token != Token::Reflect)
            {
                continue;
            }
            if (end - ts == 2
                && direct_meta_template_names.contains(ts[1].range.begin))
            {
                continue;
            }
            if (short_class_reflections.contains(
                    {node.range.begin, node.range.end()}
                ))
            {
                continue;
            }
            auto q = std::next(ts);
            if (q != end && q->token == Token::ScopeResolution)
            {
                ++q;
            }
            bool shape = q != end;
            for (bool name = true; q != end; ++q, name = !name)
            {
                if (q->token
                    != (name ? Token::Identifier : Token::ScopeResolution))
                {
                    shape = false;
                    break;
                }
            }
            if (!shape || std::prev(end)->token != Token::Identifier)
            {
                continue;
            }
            pg::Index choice = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 2
                    && cfg::rhs[rule.offset + 1]
                           == grammar_symbol("reflection-name"))
                {
                    if (choice != pg::none)
                    {
                        choice = pg::none;
                        break;
                    }
                    choice = a;
                }
            }
            if (choice != pg::none)
            {
                choices.push_back({j, choice});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("nested-name-specifier")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - ts < 4 || ts->token != Token::SpliceBegin
                || std::prev(end)->token != Token::ScopeResolution
                || std::prev(end, 2)->token != Token::SpliceEnd)
            {
                continue;
            }
            pg::Index choice = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 2
                    && cfg::rhs[rule.offset]
                           == grammar_symbol("splice-scope-specifier"))
                {
                    if (choice != pg::none)
                    {
                        choice = pg::none;
                        break;
                    }
                    choice = a;
                }
            }
            if (choice != pg::none)
            {
                choices.push_back({j, choice});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("static_assert-message")
                || node.count < 2)
            {
                continue;
            }
            auto begin = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (begin == end
                || !std::ranges::all_of(
                    std::ranges::subrange(begin, end),
                    [](auto& t)
                    {
                        return t.token >= Token::StringLiteral
                               && t.token <= Token::RawStringLiteralWide;
                    }
                ))
            {
                continue;
            }
            pg::Index choice = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset] == grammar_symbol("unevaluated-string"))
                {
                    if (choice != pg::none)
                    {
                        choice = pg::none;
                        break;
                    }
                    choice = a;
                }
            }
            if (choice != pg::none)
            {
                choices.push_back({j, choice});
            }
        }

        // A simple friend type list has no declarators. Select the
        // dedicated grammar production instead of the overlapping legacy
        // standalone elaborated declaration or no-type function parse.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || (node.symbol != grammar_symbol("member-declaration")
                    && node.symbol != grammar_symbol("name-declaration"))
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            // A deleted definition with a reason overlaps an initializer
            // parsed as a delete-expression. Require an actual function-body
            // alternative, not just the token sequence in a variable initializer.
            if (end - ts >= 6 && end[-1].token == Token::Semicolon
                && end[-2].token == Token::RightParen
                && end[-4].token == Token::LeftParen
                && end[-5].token == Token::KwDelete
                && end[-6].token == Token::Assign)
            {
                for (auto alt = node.first; alt != pg::none;
                     alt = it->forest->alternative(alt).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(alt).rule];
                    if (rule.size == 1 && cfg::rhs[rule.offset] == grammar_symbol("function-definition"))
                    {
                        choices.push_back({j, alt});
                        break;
                    }
                }
                continue;
            }
            if (end - ts < 3 || ts->token != Token::KwFriend
                || std::prev(end)->token != Token::Semicolon)
            {
                continue;
            }
            auto q     = std::next(ts);
            bool shape = true;
            while (q != std::prev(end))
            {
                if (q->token == Token::KwClass || q->token == Token::KwStruct
                    || q->token == Token::KwUnion)
                {
                    ++q;
                }
                if (q != std::prev(end) && q->token == Token::ScopeResolution)
                {
                    ++q;
                }
                bool first_seg = true;
                while (q != std::prev(end))
                {
                    if (!first_seg)
                    {
                        if (q->token != Token::ScopeResolution)
                        {
                            break;
                        }
                        ++q;
                    }
                    first_seg = false;
                    if (q == std::prev(end) || q->token != Token::Identifier)
                    {
                        shape = false;
                        break;
                    }
                    ++q;
                    if (q != std::prev(end) && q->token == Token::Less)
                    {
                        int ang = 1, par = 0, brk = 0;
                        ++q;
                        while (q != std::prev(end) && ang > 0)
                        {
                            if (q->token == Token::LeftParen)
                            {
                                ++par;
                            }
                            else if (q->token == Token::RightParen && par)
                            {
                                --par;
                            }
                            else if (q->token == Token::LeftBracket)
                            {
                                ++brk;
                            }
                            else if (q->token == Token::RightBracket && brk)
                            {
                                --brk;
                            }
                            else if (par == 0 && brk == 0)
                            {
                                if (q->token == Token::Less)
                                {
                                    ++ang;
                                }
                                else if (q->token == Token::Greater)
                                {
                                    --ang;
                                }
                                else if (q->token == Token::ShiftRight)
                                {
                                    ang = std::max(0, ang - 2);
                                }
                            }
                            ++q;
                        }
                        if (ang != 0)
                        {
                            shape = false;
                            break;
                        }
                    }
                }
                if (!shape)
                {
                    break;
                }
                if (q == std::prev(end))
                {
                    break;
                }
                if (q->token != Token::Comma)
                {
                    shape = false;
                    break;
                }
                ++q;
                if (q == std::prev(end))
                {
                    shape = false;
                    break;
                }
            }
            if (!shape)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset]
                           == grammar_symbol("friend-type-declaration"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = a;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // Disambiguate standalone nested `enum ... { ... };` / `struct ... {
        // ... };` member-declaration
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || (node.symbol != grammar_symbol("member-declaration")
                    && node.symbol != grammar_symbol("name-declaration"))
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - ts < 4
                || (ts->token != Token::KwEnum && ts->token != Token::KwStruct
                    && ts->token != Token::KwClass
                    && ts->token != Token::KwUnion)
                || std::prev(end)->token != Token::Semicolon
                || std::prev(end, 2)->token != Token::RightBrace)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule    = cfg::rules[it->forest->alternative(a).rule];
                bool has_std = false;
                for (std::uint16_t ri = 0; ri < rule.size; ++ri)
                {
                    if (cfg::rhs[rule.offset + ri]
                        == grammar_symbol("standalone-type-declaration"))
                    {
                        has_std = true;
                        break;
                    }
                }
                if (has_std)
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = a;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }

        // A direct function declarator ending in '= 0' has a pure
        // specifier, including unparenthesized pointer/reference return
        // declarators. Leave parenthesized/indirect names pending.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("member-declarator")
                || node.count < 2)
            {
                continue;
            }
            auto first = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - first == 3 && first->token == Token::Identifier
                && first != tokens.begin()
                && source.copy(std::prev(end)->range) == "0"
                && source.copy(std::prev(end, 2)->range) == "=")
            {
                // A simple field with a directly preceding built-in scalar
                // specifier cannot be a pure virtual function. Do not apply
                // this shortcut to a named (possibly function-type) alias.
                auto prev = first;
                while (prev != tokens.begin()
                       && (std::prev(prev)->token == Token::KwConst
                           || std::prev(prev)->token == Token::KwVolatile))
                {
                    --prev;
                }
                if (prev != tokens.begin())
                {
                    auto ptk = std::prev(prev)->token;
                    bool non_fn_type =
                        (ptk == Token::KwInt || ptk == Token::KwBool
                         || ptk == Token::KwChar || ptk == Token::KwShort
                         || ptk == Token::KwLong || ptk == Token::KwSigned
                         || ptk == Token::KwUnsigned || ptk == Token::KwFloat
                         || ptk == Token::KwDouble || ptk == Token::Star
                         || ptk == Token::Greater);
                    if (!non_fn_type && ptk == Token::Identifier)
                    {
                        if (auto nm =
                                decode(source.copy(std::prev(prev)->range)))
                        {
                            auto fnd = lookup(f.scope, *nm, start + 1);
                            if (fnd.status == Status::Valid
                                && fnd.symbols.size() == 1
                                && scopes_.get(fnd.symbols.front()).kind
                                       == NameKind::Type
                                && types_.get(scopes_.get(fnd.symbols.front())
                                                  .type)
                                           .kind
                                       != TypeKind::Function)
                            {
                                non_fn_type = true;
                            }
                            else if (
                                has_region_type_param(
                                    *nm,
                                    std::prev(prev)->range.begin
                                )
                                || class_type_names.contains(*nm)
                            )
                            {
                                non_fn_type = true;
                            }
                        }
                    }
                    if (non_fn_type)
                    {
                        pg::Index init = pg::none;
                        for (auto a = node.first; a != pg::none;
                             a      = it->forest->alternative(a).next)
                        {
                            auto rule =
                                cfg::rules[it->forest->alternative(a).rule];
                            if (rule.size != 2
                                || cfg::rhs[rule.offset]
                                       != grammar_symbol("declarator")
                                || cfg::rhs[rule.offset + 1]
                                       != cfg::Find(
                                           "brace-or-equal-initializer"
                                       ))
                            {
                                continue;
                            }
                            if (init != pg::none)
                            {
                                init = pg::none;
                                break;
                            }
                            init = a;
                        }
                        if (init != pg::none)
                        {
                            choices.push_back({j, init});
                        }
                    }
                }
                continue;
            }
            if (end - first < 5 || source.copy(std::prev(end)->range) != "0"
                || source.copy(std::prev(end, 2)->range) != "=")
            {
                continue;
            }
            auto name = first;
            while (name != end)
            {
                auto spelling = source.copy(name->range);
                if (spelling != "*" && spelling != "&" && spelling != "&&")
                {
                    break;
                }
                ++name;
                if (spelling == "*")
                {
                    while (name != end
                           && (name->token == Token::KwConst
                               || name->token == Token::KwVolatile))
                    {
                        ++name;
                    }
                }
            }
            if (end - name < 5 || name->token != Token::Identifier
                || std::next(name)->token != Token::LeftParen)
            {
                continue;
            }
            auto     q     = std::next(name);
            unsigned depth = 0;
            for (; q != std::prev(end, 2); ++q)
            {
                if (q->token == Token::LeftParen)
                {
                    ++depth;
                }
                else if (q->token == Token::RightParen && depth && !--depth)
                {
                    ++q;
                    break;
                }
            }
            if (depth
                || !std::ranges::all_of(
                    std::ranges::subrange(q, std::prev(end, 2)),
                    [](auto& t)
                    {
                        return t.token == Token::KwConst
                               || t.token == Token::KwVolatile
                               || t.token == Token::KwNoexcept;
                    }
                ))
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto& alt  = it->forest->alternative(a);
                auto  rule = cfg::rules[alt.rule];
                if (rule.size != 4
                    || cfg::rhs[rule.offset + 3]
                           != grammar_symbol("$?pure-specifier"))
                {
                    continue;
                }
                if (chosen != pg::none)
                {
                    chosen = pg::none;
                    break;
                }
                chosen = a;
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // [stmt.ambig]: when the first identifier is proven to be a type,
        // a simple pointer/reference declaration takes precedence over
        // the expression form. Unknown or shadowed names remain pending.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || (node.symbol != grammar_symbol("statement")
                    && node.symbol != grammar_symbol("init-statement")
                    && node.symbol != grammar_symbol("condition"))
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - ts < 4)
            {
                continue;
            }
            auto p            = ts;
            bool has_typename = false;
            while (p != end
                   && (p->token == Token::KwTypename
                       || p->token == Token::KwConst
                       || p->token == Token::KwVolatile))
            {
                if (p->token == Token::KwTypename)
                {
                    has_typename = true;
                }
                ++p;
            }
            if (p == end)
            {
                continue;
            }
            auto type_begin = p;
            bool abs        = (p->token == Token::ScopeResolution);
            if (abs)
            {
                ++p;
            }
            std::vector<std::string> qchain;
            bool                     saw_template = false, chain_ok = true;
            auto                     type_end = tokens.end();
            while (p != end && p->token == Token::Identifier)
            {
                auto dec = decode(source.copy(p->range));
                if (!dec)
                {
                    chain_ok = false;
                    break;
                }
                if (!saw_template)
                {
                    qchain.push_back(std::move(*dec));
                }
                type_end = p;
                ++p;
                if (p != end && p->token == Token::Less)
                {
                    saw_template = true;
                    int ang = 1, par = 0, brk = 0;
                    ++p;
                    while (p != end && ang > 0)
                    {
                        if (p->token == Token::LeftParen)
                        {
                            ++par;
                        }
                        else if (p->token == Token::RightParen && par)
                        {
                            --par;
                        }
                        else if (p->token == Token::LeftBracket)
                        {
                            ++brk;
                        }
                        else if (p->token == Token::RightBracket && brk)
                        {
                            --brk;
                        }
                        else if (par == 0 && brk == 0)
                        {
                            if (p->token == Token::Less)
                            {
                                ++ang;
                            }
                            else if (p->token == Token::Greater)
                            {
                                --ang;
                            }
                            else if (p->token == Token::ShiftRight)
                            {
                                ang = std::max(0, ang - 2);
                            }
                        }
                        type_end = p;
                        ++p;
                    }
                    if (ang != 0)
                    {
                        chain_ok = false;
                        break;
                    }
                }
                if (p != end && p->token == Token::ScopeResolution)
                {
                    ++p;
                    if (p != end && p->token == Token::KwTemplate)
                    {
                        ++p;
                    }
                    continue;
                }
                break;
            }
            if (!chain_ok || qchain.empty() || type_end == tokens.end())
            {
                continue;
            }
            while (p != end
                   && (p->token == Token::KwConst
                       || p->token == Token::KwVolatile))
            {
                ++p;
            }
            bool saw_ptr_ref = false;
            while (p != end)
            {
                auto op = source.copy(p->range);
                if (op == "*" || op == "&" || op == "&&")
                {
                    saw_ptr_ref = true;
                    ++p;
                    while (p != end
                           && (p->token == Token::KwConst
                               || p->token == Token::KwVolatile))
                    {
                        ++p;
                    }
                }
                else
                {
                    break;
                }
            }
            if (!saw_ptr_ref || p == end || p->token != Token::Identifier
                || std::next(p) == end)
            {
                continue;
            }
            auto after = source.copy(std::next(p)->range);
            if (after != "=" && after != ";" && after != "{" && after != "(")
            {
                continue;
            }
            bool proven = has_typename;
            for (std::size_t i = 0; i < conditions.size() && !proven; ++i)
            {
                if (conditions[i].kind == cfg::Predicate::TypeName
                    && facts[i] == pg::Evidence::Proven
                    && conditions[i].range.begin == type_begin->range.begin
                    && conditions[i].range.end() == type_end->range.end())
                {
                    proven = true;
                }
            }
            if (!proven && !abs && qchain.size() == 1 && !saw_template
                && (has_region_type_param(qchain[0], type_begin->range.begin)
                    || class_type_names.contains(qchain[0])
                    || local_type_aliases.contains(qchain[0])))
            {
                proven = true;
            }
            if (!proven)
            {
                auto found = qualified_lookup(f.scope, qchain, start + 1, abs);
                if (found.status == Status::Valid && found.symbols.size() == 1)
                {
                    auto sym = found.symbols.front();
                    if (saw_template)
                    {
                        if (record_templates_.contains(sym)
                            || ast_class_templates_.contains(sym)
                            || unary_alias_templates_.contains(sym)
                            || ast_alias_templates_.contains(sym))
                        {
                            proven = true;
                        }
                    }
                    else if (scopes_.get(sym).kind == NameKind::Type)
                    {
                        proven = true;
                    }
                }
            }
            if (!proven)
            {
                continue;
            }
            auto target_rhs  = (node.symbol == grammar_symbol("statement"))
                                   ? grammar_symbol("declaration-statement")
                               : (node.symbol == grammar_symbol("init-statement"))
                                   ? grammar_symbol("simple-declaration")
                                   : grammar_symbol("condition-declaration");
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size == 1 && cfg::rhs[rule.offset] == target_rhs)
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // C++26 pack indexing in a type-id takes precedence over treating
        // the ellipsis and brackets as an abstract pack declarator. Only
        // choose when the full indexed type has a proven TypeName fact.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind == pg::ForestKind::Token || node.count < 2
                || (node.symbol != grammar_symbol("defining-type-id")
                    && node.symbol != grammar_symbol("type-id")
                    && node.symbol != grammar_symbol("nofun-type-id")))
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (std::distance(ts, end) < 5 || ts->token != Token::Identifier
                || std::next(ts)->token != Token::Ellipsis
                || std::next(ts, 2)->token != Token::LeftBracket)
            {
                continue;
            }
            std::size_t     brackets = 0;
            ast::ByteOffset through  = 0;
            for (auto jt = std::next(ts, 2); jt != end; ++jt)
            {
                if (jt->token == Token::LeftBracket)
                {
                    ++brackets;
                }
                else if (
                    jt->token == Token::RightBracket && brackets && !--brackets
                )
                {
                    through = jt->range.end();
                    break;
                }
            }
            if (!through)
            {
                continue;
            }
            bool proven = false;
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                if (conditions[i].kind == cfg::Predicate::TypeName
                    && conditions[i].range.begin == node.range.begin
                    && conditions[i].range.end() == through
                    && facts[i] == pg::Evidence::Proven)
                {
                    proven = true;
                }
            }
            if (!proven)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto& a = it->forest->alternative(alt);
                if (a.left != pg::none && nodes[a.left].range.end() >= through)
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // [temp.arg]/2: In a template-argument, an ambiguity between a type-id
        // and a constant-expression (e.g. function type `R(Args...)`) resolves
        // to type-id once the leading type specifier is proven (builtin type or
        // proven TypeName).
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("template-argument")
                || node.count != 2)
            {
                continue;
            }
            pg::Index tid      = pg::none;
            bool      has_expr = false;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 1)
                {
                    auto sub = cfg::rhs[rule.offset];
                    if (sub == grammar_symbol("type-id"))
                    {
                        tid = a;
                    }
                    else if (sub == grammar_symbol("constant-expression"))
                    {
                        has_expr = true;
                    }
                }
            }
            if (tid == pg::none || !has_expr)
            {
                continue;
            }
            auto ft = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (ft == tokens.end())
            {
                continue;
            }
            bool proven_lead = false;
            switch (ft->token)
            {
                case Token::KwVoid:
                case Token::KwBool:
                case Token::KwChar:
                case Token::KwChar8T:
                case Token::KwChar16T:
                case Token::KwChar32T:
                case Token::KwWcharT:
                case Token::KwShort:
                case Token::KwInt:
                case Token::KwLong:
                case Token::KwSigned:
                case Token::KwUnsigned:
                case Token::KwFloat:
                case Token::KwDouble:
                case Token::KwAuto:
                case Token::KwConst:
                case Token::KwVolatile:
                case Token::KwTypename:
                    proven_lead = true;
                    break;
                default:
                    break;
            }
            if (!proven_lead)
            {
                for (std::size_t i = 0; i < conditions.size(); ++i)
                {
                    if ((conditions[i].kind == cfg::Predicate::TypeName
                         || conditions[i].kind == cfg::Predicate::TemplateName)
                        && conditions[i].range.begin == node.range.begin
                        && facts[i] == pg::Evidence::Proven)
                    {
                        if (conditions[i].kind == cfg::Predicate::TypeName)
                        {
                            proven_lead = true;
                            break;
                        }
                    }
                }
            }
            if (!proven_lead)
            {
                auto lend = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.end(),
                    [](auto& x, auto b)
                    {
                        return x.range.begin < b;
                    }
                );
                auto q   = ft;
                bool abs = (q != lend && q->token == Token::ScopeResolution);
                if (abs)
                {
                    ++q;
                }
                std::vector<std::string> tchain;
                while (q != lend && q->token == Token::Identifier)
                {
                    auto d = decode(source.copy(q->range));
                    if (!d)
                    {
                        tchain.clear();
                        break;
                    }
                    tchain.push_back(std::move(*d));
                    ++q;
                    if (q != lend && q->token == Token::ScopeResolution)
                    {
                        ++q;
                        continue;
                    }
                    break;
                }
                if (!tchain.empty() && q != lend && q->token == Token::Less)
                {
                    int  ang = 1, par = 0, brk = 0;
                    auto r = std::next(q);
                    for (; r != lend && ang > 0; ++r)
                    {
                        if (r->token == Token::LeftParen)
                        {
                            ++par;
                        }
                        else if (r->token == Token::RightParen && par)
                        {
                            --par;
                        }
                        else if (r->token == Token::LeftBracket)
                        {
                            ++brk;
                        }
                        else if (r->token == Token::RightBracket && brk)
                        {
                            --brk;
                        }
                        else if (par == 0 && brk == 0)
                        {
                            if (r->token == Token::Less)
                            {
                                ++ang;
                            }
                            else if (r->token == Token::Greater)
                            {
                                --ang;
                            }
                            else if (r->token == Token::ShiftRight)
                            {
                                ang = std::max(0, ang - 2);
                            }
                        }
                    }
                    if (ang == 0 && r == lend)
                    {
                        auto found =
                            qualified_lookup(f.scope, tchain, start + 1, abs);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1)
                        {
                            auto tid_sym = found.symbols.front();
                            if (record_templates_.contains(tid_sym)
                                || ast_class_templates_.contains(tid_sym)
                                || unary_alias_templates_.contains(tid_sym)
                                || ast_alias_templates_.contains(tid_sym))
                            {
                                proven_lead = true;
                            }
                        }
                    }
                }
            }
            if (proven_lead)
            {
                choices.push_back({j, tid});
            }
        }
        // A type/value pack argument (direct `Ts...` or compound
        // `decay_t<Ts>...`, `Ts&...`) followed by ellipsis expands the template
        // argument; the ellipsis is not an abstract-pack declarator.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind == pg::ForestKind::Token || node.count < 2)
            {
                continue;
            }
            if (node.kind == pg::ForestKind::Symbol
                && node.symbol != grammar_symbol("template-argument-list")
                && node.symbol != grammar_symbol("type-trait-argument-list"))
            {
                continue;
            }
            auto first = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (end - first < 2 || std::prev(end)->token != Token::Ellipsis)
            {
                continue;
            }
            bool has_pack = false;
            for (auto qt = first; qt != std::prev(end); ++qt)
            {
                if (qt->token == Token::Identifier)
                {
                    if (auto nm = decode(source.copy(qt->range));
                        nm
                        && (type_packs.contains(*nm)
                            || value_packs.contains(*nm)))
                    {
                        has_pack = true;
                        break;
                    }
                }
            }
            if (!has_pack)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto& alt = it->forest->alternative(a);
                if (alt.right != pg::none
                    && nodes[alt.right].range == std::prev(end)->range)
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = a;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("parameter-declaration-clause")
                || node.count < 2)
            {
                continue;
            }
            auto first = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto v)
                {
                    return t.range.begin < v;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto v)
                {
                    return t.range.begin < v;
                }
            );
            if (end - first < 2 || std::prev(end)->token != Token::Ellipsis
                || std::prev(end, 2)->token == Token::Comma
                || std::prev(end, 2)->token == Token::Ellipsis)
            {
                continue;
            }
            bool has_pack = false, inner_top_ellipsis = false;
            int  ang = 0, par = 0, brk = 0;
            for (auto qt = std::prev(end); qt != first;)
            {
                --qt;
                auto atk = qt->token;
                if (atk == Token::RightParen)
                {
                    ++par;
                }
                else if (atk == Token::LeftParen && par)
                {
                    --par;
                }
                else if (atk == Token::RightBracket)
                {
                    ++brk;
                }
                else if (atk == Token::LeftBracket && brk)
                {
                    --brk;
                }
                else if (atk == Token::Greater)
                {
                    ++ang;
                }
                else if (atk == Token::ShiftRight)
                {
                    ang += 2;
                }
                else if (atk == Token::Less && ang)
                {
                    --ang;
                }
                else if (par == 0 && brk == 0 && ang == 0)
                {
                    if (atk == Token::Comma)
                    {
                        break;
                    }
                    if (atk == Token::Ellipsis)
                    {
                        inner_top_ellipsis = true;
                        break;
                    }
                }
                if (atk == Token::Identifier)
                {
                    if (auto nm = decode(source.copy(qt->range));
                        nm
                        && (type_packs.contains(*nm)
                            || value_packs.contains(*nm)))
                    {
                        has_pack = true;
                    }
                }
            }
            if (!has_pack || inner_top_ellipsis)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset]
                           == grammar_symbol("parameter-declaration-list"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // [dcl.meaning.general]/1: A parameter-declaration's declarator-id is
        // never qualified, so `T::U [= init]` is an unnamed parameter of type
        // `T::U`, never a parameter of type `T` with declarator `::U`.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("parameter-declaration")
                || node.count < 2)
            {
                continue;
            }
            auto is_bad_decl_node = [&](pg::Index nidx) -> bool
            {
                if (nidx == pg::none
                    || nodes[nidx].kind != pg::ForestKind::Symbol
                    || nodes[nidx].symbol != grammar_symbol("declarator"))
                {
                    return false;
                }
                auto dts = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    nodes[nidx].range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto dend = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    nodes[nidx].range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (dts == dend || dts->token != Token::ScopeResolution)
                {
                    return false;
                }
                int par = 0, brk = 0, ang = 0;
                for (auto qt = dts; qt != dend; ++qt)
                {
                    auto tk = qt->token;
                    if (tk == Token::LeftParen)
                    {
                        ++par;
                    }
                    else if (tk == Token::RightParen && par)
                    {
                        --par;
                    }
                    else if (tk == Token::LeftBracket)
                    {
                        ++brk;
                    }
                    else if (tk == Token::RightBracket && brk)
                    {
                        --brk;
                    }
                    else if (tk == Token::Less)
                    {
                        ++ang;
                    }
                    else if (tk == Token::Greater && ang)
                    {
                        --ang;
                    }
                    else if (tk == Token::ShiftRight && ang >= 2)
                    {
                        ang -= 2;
                    }
                    else if (par == 0 && brk == 0 && ang == 0)
                    {
                        if (tk == Token::Arrow)
                        {
                            break;
                        }
                        if (tk == Token::Star)
                        {
                            return false;
                        }
                    }
                }
                return true;
            };
            auto all_bad_decls = [&](auto& self, pg::Index alt_idx) -> bool
            {
                auto& ca = it->forest->alternative(alt_idx);
                if (is_bad_decl_node(ca.right) || is_bad_decl_node(ca.left))
                {
                    return true;
                }
                if (ca.left != pg::none
                    && nodes[ca.left].kind == pg::ForestKind::Intermediate
                    && nodes[ca.left].first != pg::none)
                {
                    for (auto sa = nodes[ca.left].first; sa != pg::none;
                         sa      = it->forest->alternative(sa).next)
                    {
                        if (!self(self, sa))
                        {
                            return false;
                        }
                    }
                    return true;
                }
                return false;
            };
            pg::Index abs_alt      = pg::none;
            bool      multi_abs    = false;
            bool      saw_bad_decl = false;
            bool      other_alt    = false;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule    = cfg::rules[it->forest->alternative(a).rule];
                bool has_abs = false, has_decl = false;
                for (std::uint32_t ri = 0; ri < rule.size; ++ri)
                {
                    auto sym = cfg::rhs[rule.offset + ri];
                    if (sym == grammar_symbol("$?abstract-declarator"))
                    {
                        has_abs = true;
                    }
                    else if (sym == grammar_symbol("declarator"))
                    {
                        has_decl = true;
                    }
                }
                if (has_abs)
                {
                    if (abs_alt != pg::none)
                    {
                        multi_abs = true;
                    }
                    else
                    {
                        abs_alt = a;
                    }
                }
                else if (has_decl && all_bad_decls(all_bad_decls, a))
                {
                    saw_bad_decl = true;
                }
                else
                {
                    other_alt = true;
                }
            }
            if (abs_alt != pg::none && !multi_abs && saw_bad_decl && !other_alt)
            {
                choices.push_back({j, abs_alt});
            }
        }
        // In a template-parameter, `class/typename/Concept [ellipsis] [id] [=
        // default]` is a type-parameter, not an elaborated-type non-type
        // parameter (which would have two identifiers before '=').
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("template-parameter")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (ts == end)
            {
                continue;
            }
            bool tp_shape = false;
            if (ts->token == Token::KwClass || ts->token == Token::KwTypename)
            {
                auto q = std::next(ts);
                if (q != end && q->token == Token::Ellipsis)
                {
                    ++q;
                }
                if (q != end && q->token == Token::Identifier)
                {
                    ++q;
                }
                if (q == end || q->token == Token::Assign)
                {
                    tp_shape = true;
                }
            }
            else
            {
                for (std::size_t ci = 0; ci < conditions.size(); ++ci)
                {
                    if (conditions[ci].kind == cfg::Predicate::ConceptName
                        && facts[ci] == pg::Evidence::Proven
                        && conditions[ci].range.begin >= node.range.begin
                        && conditions[ci].range.end() <= node.range.end())
                    {
                        tp_shape = true;
                        break;
                    }
                }
            }
            if (!tp_shape)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset] == grammar_symbol("type-parameter"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("unary-expression")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (std::distance(ts, end) >= 2 && ts->token == Token::BitwiseNot)
            {
                pg::Index chosen = pg::none;
                for (auto alt = node.first; alt != pg::none;
                     alt      = it->forest->alternative(alt).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(alt).rule];
                    if (rule.size == 2
                        && cfg::rhs[rule.offset] == grammar_symbol("unary-operator"))
                    {
                        if (chosen != pg::none)
                        {
                            chosen = pg::none;
                            break;
                        }
                        chosen = alt;
                    }
                }
                if (chosen != pg::none)
                {
                    choices.push_back({j, chosen});
                    continue;
                }
            }
            if (std::distance(ts, end) >= 4 && ts->token == Token::Identifier
                && std::next(ts)->token == Token::LeftParen
                && std::prev(end)->token == Token::RightParen)
            {
                auto sp = source.copy(ts->range);
                if (sp == "__is_trivially_copyable"
                    || sp == "__is_trivially_destructible" || sp == "__is_empty"
                    || sp == "__is_class" || sp == "__is_enum"
                    || sp == "__is_abstract" || sp == "__is_final"
                    || sp == "__is_destructible" || sp == "__is_nothrow_destructible"
                    || sp == "__is_base_of" || sp == "__is_convertible_to"
                    || sp == "__is_constructible"
                    || sp == "__is_nothrow_constructible")
                {
                    pg::Index chosen = pg::none;
                    for (auto alt = node.first; alt != pg::none;
                         alt      = it->forest->alternative(alt).next)
                    {
                        auto rule =
                            cfg::rules[it->forest->alternative(alt).rule];
                        if (rule.size == 4
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("type-trait-name"))
                        {
                            if (chosen != pg::none)
                            {
                                chosen = pg::none;
                                break;
                            }
                            chosen = alt;
                        }
                    }
                    if (chosen != pg::none)
                    {
                        choices.push_back({j, chosen});
                        continue;
                    }
                }
                if (sp == "__builtin_bit_cast" || sp == "__builtin_offsetof")
                {
                    pg::Index chosen = pg::none;
                    for (auto alt = node.first; alt != pg::none;
                         alt      = it->forest->alternative(alt).next)
                    {
                        auto rule =
                            cfg::rules[it->forest->alternative(alt).rule];
                        if (rule.size == 6
                            && cfg::rhs[rule.offset]
                                   == (sp == "__builtin_bit_cast"
                                        ? grammar_symbol("@builtin_bit_cast")
                                        : grammar_symbol("@builtin_offsetof")))
                        {
                            if (chosen != pg::none)
                            {
                                chosen = pg::none;
                                break;
                            }
                            chosen = alt;
                        }
                    }
                    if (chosen != pg::none)
                    {
                        choices.push_back({j, chosen});
                        continue;
                    }
                }
                if (sp == "__builtin_va_arg")
                {
                    pg::Index chosen = pg::none;
                    for (auto alt = node.first; alt != pg::none;
                         alt      = it->forest->alternative(alt).next)
                    {
                        auto rule =
                            cfg::rules[it->forest->alternative(alt).rule];
                        if (rule.size == 6
                            && cfg::rhs[rule.offset]
                                   == grammar_symbol("@builtin_va_arg"))
                        {
                            if (chosen != pg::none)
                            {
                                chosen = pg::none;
                                break;
                            }
                            chosen = alt;
                        }
                    }
                    if (chosen != pg::none)
                    {
                        choices.push_back({j, chosen});
                        continue;
                    }
                }
            }
            if (std::distance(ts, end) < 4 || ts->token != Token::KwSizeof
                || std::next(ts)->token != Token::LeftParen
                || std::prev(end)->token != Token::RightParen)
            {
                continue;
            }
            auto q = std::next(ts, 2), last = std::prev(end, 2);
            auto first = q;
            bool shape = last->token == Token::Identifier;
            if (q != last && q->token == Token::ScopeResolution)
            {
                ++q;
            }
            for (bool want_name = true; q != std::prev(end);
                 ++q, want_name = !want_name)
            {
                if (q->token
                    != (want_name ? Token::Identifier : Token::ScopeResolution))
                {
                    shape = false;
                    break;
                }
            }
            bool array_type = first->token == Token::Identifier;
            auto at         = std::next(first);
            if (at == std::prev(end))
            {
                array_type = false;
            }
            while (array_type && at != std::prev(end))
            {
                if (std::prev(end) - at < 3 || at->token != Token::LeftBracket
                    || std::next(at)->token != Token::IntegerLiteralDecimal
                    || std::next(at, 2)->token != Token::RightBracket)
                {
                    array_type = false;
                    break;
                }
                at += 3;
            }
            auto qualified_template_operand = [&](ast::ByteRange range)
            {
                if (range.begin <= first->range.begin
                    || range.end() != last->range.end()
                    || (last->token != Token::Greater
                        && last->token != Token::ShiftRight))
                {
                    return false;
                }
                auto name = std::lower_bound(
                    first,
                    std::prev(end),
                    range.begin,
                    [](auto& t, auto pos)
                    {
                        return t.range.begin < pos;
                    }
                );
                if (name == std::prev(end) || name->range.begin != range.begin
                    || name->token != Token::Identifier
                    || std::next(name) == std::prev(end)
                    || std::next(name)->token != Token::Less)
                {
                    return false;
                }
                auto prefix = first;
                if (prefix->token == Token::ScopeResolution)
                {
                    ++prefix;
                }
                while (prefix != name)
                {
                    if (name - prefix < 2 || prefix->token != Token::Identifier
                        || std::next(prefix)->token != Token::ScopeResolution)
                    {
                        return false;
                    }
                    prefix += 2;
                }
                return true;
            };
            bool proven = false;
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                if (conditions[i].kind == cfg::Predicate::TypeName
                    && facts[i] == pg::Evidence::Proven
                    && ((array_type && conditions[i].range == first->range)
                        || (shape && conditions[i].range == last->range)
                        || (conditions[i].range.begin == first->range.begin
                            && conditions[i].range.end() == last->range.end())
                        || qualified_template_operand(conditions[i].range)))
                {
                    proven = true;
                }
            }
            if (!proven && trim(prefix).starts_with("static_assert")
                && last->token == Token::Greater)
            {
                auto q        = first;
                bool absolute = q->token == Token::ScopeResolution;
                if (absolute)
                {
                    ++q;
                }
                std::vector<std::string> names;
                while (q < last && q->token == Token::Identifier)
                {
                    auto name = decode(source.copy(q->range));
                    if (!name)
                    {
                        names.clear();
                        break;
                    }
                    names.push_back(*name);
                    ++q;
                    if (q < last && q->token == Token::ScopeResolution)
                    {
                        ++q;
                        continue;
                    }
                    break;
                }
                if ((absolute || names.size() > 1) && q < last
                    && q->token == Token::Less
                    && std::ranges::none_of(
                        std::ranges::subrange(tokens.begin(), first),
                        [](auto& t)
                        {
                            return t.token == Token::LeftBrace
                                   || t.token == Token::KwTemplate;
                        }
                    ))
                {
                    auto found =
                        qualified_lookup(f.scope, names, start + 1, absolute);
                    if (found.status == Status::Valid
                        && found.symbols.size() == 1)
                    {
                        auto id = found.symbols.front();
                        proven  = (template_ids_.contains(id)
                                   || ast_class_templates_.contains(id)
                                   || ast_alias_templates_.contains(id))
                                  && !function_templates_.contains(id)
                                  && !ast_function_templates_.contains(id)
                                  && !concepts_.contains(id);
                    }
                }
            }
            if (!proven)
            {
                if (std::distance(ts, end) == 4
                    && first->token == Token::Identifier)
                {
                    if (auto nm = decode(source.copy(first->range)))
                    {
                        bool maybe_type =
                            has_region_type_param(*nm, first->range.begin)
                            || class_type_names.contains(*nm)
                            || local_type_aliases.contains(*nm);
                        if (!maybe_type)
                        {
                            auto fnd = lookup(f.scope, *nm, start + 1);
                            if (fnd.status == Status::Valid
                                && fnd.symbols.size() == 1)
                            {
                                auto dk = scopes_.get(fnd.symbols.front()).kind;
                                if (dk == NameKind::Type
                                    || (dk == NameKind::Template
                                        && !scopes_.get(fnd.symbols.front())
                                                .function_template))
                                {
                                    maybe_type = true;
                                }
                            }
                        }
                        if (!maybe_type)
                        {
                            pg::Index chosen = pg::none;
                            for (auto alt = node.first; alt != pg::none;
                                 alt      = it->forest->alternative(alt).next)
                            {
                                auto rule =
                                    cfg::rules[it->forest->alternative(alt)
                                                   .rule];
                                if (rule.size == 2
                                    && cfg::rhs[rule.offset]
                                           == grammar_symbol("KwSizeof"))
                                {
                                    if (chosen != pg::none)
                                    {
                                        chosen = pg::none;
                                        break;
                                    }
                                    chosen = alt;
                                }
                            }
                            if (chosen != pg::none)
                            {
                                choices.push_back({j, chosen});
                            }
                        }
                    }
                }
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size != 4)
                {
                    continue;
                }
                auto rhs = cfg::rhs[rule.offset + 2];
                if (rhs == grammar_symbol("nofun-type-id"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // Disambiguate `name-declaration` (`deduction-guide` vs
        // `nodeclspec-function-declaration`).
        if (it->forest->contains("deduction-guide"))
        {
            for (pg::Index j = 0; j < nodes.size(); ++j)
            {
                auto& node = nodes[j];
                if (node.kind != pg::ForestKind::Symbol
                    || node.symbol != grammar_symbol("name-declaration")
                    || node.count < 2)
                {
                    continue;
                }
                pg::Index guide_alt = pg::none;
                for (auto alt = node.first; alt != pg::none;
                     alt      = it->forest->alternative(alt).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(alt).rule];
                    if (rule.size == 1
                        && cfg::rhs[rule.offset]
                               == grammar_symbol("deduction-guide"))
                    {
                        guide_alt = alt;
                        break;
                    }
                }
                if (guide_alt == pg::none)
                {
                    continue;
                }
                auto ts = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto end = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto q = ts;
                if (q != end && q->token == Token::KwExplicit)
                {
                    ++q;
                    if (q != end && q->token == Token::LeftParen)
                    {
                        ++q;
                        int pd = 1;
                        while (q != end && pd > 0)
                        {
                            if (q->token == Token::LeftParen)
                            {
                                ++pd;
                            }
                            else if (q->token == Token::RightParen)
                            {
                                --pd;
                            }
                            ++q;
                        }
                    }
                }
                if (q != end && q->token == Token::Identifier
                    && std::next(q) != end
                    && std::next(q)->token == Token::LeftParen && end - q >= 6
                    && std::prev(end)->token == Token::Semicolon)
                {
                    auto rp = std::next(q, 2);
                    int  pd = 1;
                    while (rp != end && pd > 0)
                    {
                        if (rp->token == Token::LeftParen)
                        {
                            ++pd;
                        }
                        else if (rp->token == Token::RightParen)
                        {
                            --pd;
                        }
                        if (pd > 0)
                        {
                            ++rp;
                        }
                    }
                    if (pd == 0 && rp != end && std::next(rp) != end
                        && std::next(rp)->token == Token::Arrow
                        && std::ranges::none_of(
                            std::ranges::subrange(q, end),
                            [](auto& t)
                            {
                                return t.token == Token::LeftBrace;
                            }
                        ))
                    {
                        choices.push_back({j, guide_alt});
                    }
                }
            }
        }
        // [class.qual]/2: Out-of-line constructor `constexpr C::C(...)` must
        // not split into return type `C` + global declarator `::C(...)`.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("function-definition")
                || node.count != 2)
            {
                continue;
            }
            pg::Index notype_alt = pg::none, other_alt = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.predicate == cfg::Predicate::NoTypeFunction)
                {
                    notype_alt = alt;
                }
                else
                {
                    other_alt = alt;
                }
            }
            if (notype_alt == pg::none || other_alt == pg::none)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto q = ts;
            while (q != end)
            {
                auto k = q->token;
                if (k == Token::KwConstexpr || k == Token::KwConsteval
                    || k == Token::KwInline || k == Token::KwExplicit
                    || k == Token::KwVirtual || k == Token::KwFriend)
                {
                    ++q;
                    continue;
                }
                if (k == Token::LeftParen && q != ts
                    && std::prev(q)->token == Token::KwExplicit)
                {
                    ++q;
                    int pd = 1;
                    while (q != end && pd > 0)
                    {
                        if (q->token == Token::LeftParen)
                        {
                            ++pd;
                        }
                        else if (q->token == Token::RightParen)
                        {
                            --pd;
                        }
                        ++q;
                    }
                    continue;
                }
                if (k == Token::LeftBracket && std::next(q) != end
                    && std::next(q)->token == Token::LeftBracket)
                {
                    q += 2;
                    int bd = 2;
                    while (q != end && bd > 0)
                    {
                        if (q->token == Token::LeftBracket)
                        {
                            ++bd;
                        }
                        else if (q->token == Token::RightBracket)
                        {
                            --bd;
                        }
                        ++q;
                    }
                    continue;
                }
                break;
            }
            if (end - q >= 4 && q->token == Token::Identifier
                && std::next(q)->token == Token::ScopeResolution
                && std::next(q, 2)->token == Token::Identifier
                && std::next(q, 3)->token == Token::LeftParen)
            {
                auto n1 = decode(source.copy(q->range)),
                     n2 = decode(source.copy(std::next(q, 2)->range));
                if (n1 && n2 && *n1 == *n2)
                {
                    choices.push_back({j, notype_alt});
                }
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Intermediate
                || node.symbol != grammar_symbol("function-definition")
                || node.count != 2)
            {
                continue;
            }
            pg::Index ctor_alt = pg::none, paren_alt = pg::none;
            for (auto alt_i = node.first; alt_i != pg::none;
                 alt_i      = it->forest->alternative(alt_i).next)
            {
                auto& alt = it->forest->alternative(alt_i);
                if (alt.right == pg::none
                    || nodes[alt.right].kind != pg::ForestKind::Symbol
                    || nodes[alt.right].symbol != grammar_symbol("declarator"))
                {
                    continue;
                }
                auto rts = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    nodes[alt.right].range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto rend = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    nodes[alt.right].range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (rts == rend)
                {
                    continue;
                }
                if (rts->token == Token::LeftParen)
                {
                    bool has_inner_paren = false;
                    for (auto tq = std::next(rts); tq != rend; ++tq)
                    {
                        if (tq->token == Token::LeftParen)
                        {
                            has_inner_paren = true;
                            break;
                        }
                    }
                    if (!has_inner_paren)
                    {
                        paren_alt = alt_i;
                    }
                }
                else
                {
                    ctor_alt = alt_i;
                }
            }
            if (ctor_alt != pg::none && paren_alt != pg::none)
            {
                choices.push_back({j, ctor_alt});
            }
        }
        // [dcl.ambig.res]: In `init-declarator`, `fn(T)` where `T` is a known
        // type or parameter-type specifier is a function declarator, not a
        // parenthesized initializer.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("init-declarator")
                || node.count != 2)
            {
                continue;
            }
            pg::Index decl_alt = pg::none, init_alt = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size >= 1
                    && cfg::rhs[rule.offset] == grammar_symbol("declarator")
                    && (rule.size == 1
                        || cfg::rhs[rule.offset + 1]
                               != grammar_symbol("initializer")))
                {
                    decl_alt = alt;
                }
                else if (
                    rule.size == 2
                    && cfg::rhs[rule.offset + 1] == grammar_symbol("initializer")
                )
                {
                    init_alt = alt;
                }
            }
            if (decl_alt == pg::none || init_alt == pg::none)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto lp  = ts;
            int  ang = 0;
            for (; lp != end; ++lp)
            {
                if (lp->token == Token::Less && lp != ts
                    && std::prev(lp)->token == Token::Identifier)
                {
                    ++ang;
                }
                else if (
                    ang > 0
                    && (lp->token == Token::Greater
                        || lp->token == Token::ShiftRight)
                )
                {
                    ang = std::max(
                        0,
                        ang - (lp->token == Token::ShiftRight ? 2 : 1)
                    );
                }
                else if (ang == 0 && lp->token == Token::LeftParen)
                {
                    break;
                }
            }
            if (lp == end || std::next(lp) == end)
            {
                continue;
            }
            auto q             = std::next(lp);
            bool is_param_type = false;
            if (q->token == Token::RightParen || q->token == Token::Ellipsis)
            {
                is_param_type = true;
            }
            else
            {
                while (q != end
                       && (q->token == Token::KwConst
                           || q->token == Token::KwVolatile))
                {
                    ++q;
                }
                if (q != end)
                {
                    auto tk = q->token;
                    if (tk == Token::KwVoid || tk == Token::KwBool
                        || tk == Token::KwChar || tk == Token::KwChar8T
                        || tk == Token::KwChar16T || tk == Token::KwChar32T
                        || tk == Token::KwWcharT || tk == Token::KwShort
                        || tk == Token::KwInt || tk == Token::KwLong
                        || tk == Token::KwSigned || tk == Token::KwUnsigned
                        || tk == Token::KwFloat || tk == Token::KwDouble
                        || tk == Token::KwAuto || tk == Token::KwTypename
                        || tk == Token::KwDecltype || tk == Token::KwStruct
                        || tk == Token::KwClass || tk == Token::KwUnion
                        || tk == Token::KwEnum)
                    {
                        is_param_type = true;
                    }
                    else
                    {
                        bool abs_p = (q->token == Token::ScopeResolution);
                        if (abs_p)
                        {
                            ++q;
                        }
                        std::vector<std::string> pchain;
                        while (q != end && q->token == Token::Identifier)
                        {
                            if (auto nm = decode(source.copy(q->range)))
                            {
                                pchain.push_back(*nm);
                            }
                            else
                            {
                                pchain.clear();
                                break;
                            }
                            ++q;
                            if (q != end && q->token == Token::ScopeResolution)
                            {
                                ++q;
                                continue;
                            }
                            break;
                        }
                        if (!pchain.empty())
                        {
                            auto last_q = std::prev(q);
                            for (std::size_t ci = 0; ci < conditions.size();
                                 ++ci)
                            {
                                if (conditions[ci].kind
                                        == cfg::Predicate::TypeName
                                    && facts[ci] == pg::Evidence::Proven
                                    && conditions[ci].range.begin
                                           == last_q->range.begin)
                                {
                                    is_param_type = true;
                                    break;
                                }
                            }
                            if (!is_param_type && !abs_p && pchain.size() == 1)
                            {
                                auto& pnm = pchain.front();
                                if (has_region_type_param(
                                        pnm,
                                        last_q->range.begin
                                    )
                                    || class_type_names.contains(pnm)
                                    || local_type_aliases.contains(pnm))
                                {
                                    is_param_type = true;
                                }
                                else if (
                                    auto rn = region_names.find(pnm);
                                    rn != region_names.end()
                                    && rn->second.first == NameKind::Type
                                )
                                {
                                    is_param_type = true;
                                }
                            }
                            if (!is_param_type)
                            {
                                auto fnd = qualified_lookup(
                                    f.scope,
                                    pchain,
                                    start + 1,
                                    abs_p
                                );
                                if (fnd.status == Status::Valid
                                    && fnd.symbols.size() == 1)
                                {
                                    auto dk =
                                        scopes_.get(fnd.symbols.front()).kind;
                                    if (dk == NameKind::Type
                                        || (dk == NameKind::Template
                                            && !scopes_.get(fnd.symbols.front())
                                                    .function_template))
                                    {
                                        is_param_type = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (is_param_type)
            {
                // Distinguishing `var(T(x, ...))` constructor call from
                // `fn(T(param))` function declarator: after `T`, a
                // parenthesized token sequence can only be a
                // parameter-declaration if its first token starts a parameter
                // type or declarator (`)` / `*` / `&` / `&&` / `...` / `(`), or
                // a bare single identifier `T(name)` with closing `)`
                // immediately following.
                auto check_type_tok = [&](auto it_tok) -> bool
                {
                    auto k2 = it_tok->token;
                    if (k2 == Token::KwConst || k2 == Token::KwVolatile
                        || k2 == Token::KwVoid || k2 == Token::KwBool
                        || k2 == Token::KwChar || k2 == Token::KwChar8T
                        || k2 == Token::KwChar16T || k2 == Token::KwChar32T
                        || k2 == Token::KwWcharT || k2 == Token::KwShort
                        || k2 == Token::KwInt || k2 == Token::KwLong
                        || k2 == Token::KwSigned || k2 == Token::KwUnsigned
                        || k2 == Token::KwFloat || k2 == Token::KwDouble
                        || k2 == Token::KwAuto || k2 == Token::KwTypename
                        || k2 == Token::KwDecltype || k2 == Token::KwStruct
                        || k2 == Token::KwClass || k2 == Token::KwUnion
                        || k2 == Token::KwEnum)
                    {
                        return true;
                    }
                    bool abs2 = (k2 == Token::ScopeResolution);
                    if (abs2)
                    {
                        ++it_tok;
                    }
                    std::vector<std::string> c2;
                    while (it_tok != end && it_tok->token == Token::Identifier)
                    {
                        if (auto nm = decode(source.copy(it_tok->range)))
                        {
                            c2.push_back(*nm);
                        }
                        else
                        {
                            c2.clear();
                            break;
                        }
                        ++it_tok;
                        if (it_tok != end
                            && it_tok->token == Token::ScopeResolution)
                        {
                            ++it_tok;
                            continue;
                        }
                        break;
                    }
                    if (c2.empty())
                    {
                        return false;
                    }
                    auto l2 = std::prev(it_tok);
                    for (std::size_t ci = 0; ci < conditions.size(); ++ci)
                    {
                        if (conditions[ci].kind == cfg::Predicate::TypeName
                            && facts[ci] == pg::Evidence::Proven
                            && conditions[ci].range.begin == l2->range.begin)
                        {
                            return true;
                        }
                    }
                    if (!abs2 && c2.size() == 1)
                    {
                        auto& n2 = c2.front();
                        if (has_region_type_param(n2, l2->range.begin)
                            || class_type_names.contains(n2)
                            || local_type_aliases.contains(n2))
                        {
                            return true;
                        }
                        if (auto rn = region_names.find(n2);
                            rn != region_names.end()
                            && rn->second.first == NameKind::Type)
                        {
                            return true;
                        }
                    }
                    auto f2 = qualified_lookup(f.scope, c2, start + 1, abs2);
                    return f2.status == Status::Valid && f2.symbols.size() == 1
                           && (scopes_.get(f2.symbols.front()).kind
                                   == NameKind::Type
                               || (scopes_.get(f2.symbols.front()).kind
                                       == NameKind::Template
                                   && !scopes_.get(f2.symbols.front())
                                           .function_template));
                };
                if (q != end && q->token == Token::LeftParen
                    && std::next(q) != end)
                {
                    auto inner = std::next(q);
                    auto ik    = inner->token;
                    bool decl_paren =
                        (ik == Token::RightParen || ik == Token::Star
                         || ik == Token::BitwiseAnd || ik == Token::LogicalAnd
                         || ik == Token::Ellipsis || ik == Token::LeftParen
                         || ik == Token::LeftBracket || check_type_tok(inner));
                    if (!decl_paren && ik == Token::Identifier
                        && std::next(inner) != end
                        && std::next(inner)->token == Token::RightParen)
                    {
                        decl_paren = true;
                    }
                    if (!decl_paren)
                    {
                        is_param_type = false;
                    }
                }
            }
            if (is_param_type)
            {
                choices.push_back({j, decl_alt});
            }
            else if (q->token != Token::LeftBracket)
            {
                choices.push_back({j, init_alt});
            }
        }
        std::set<std::pair<ast::ByteOffset, ast::ByteOffset>> nttp_arg_spans;
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("simple-template-id"))
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (end - ts < 3 || ts->token != Token::Identifier
                || std::next(ts)->token != Token::Less)
            {
                continue;
            }
            std::vector<std::string> tchain;
            if (auto d = decode(source.copy(ts->range)))
            {
                tchain.push_back(*d);
            }
            else
            {
                continue;
            }
            bool abs = false;
            auto q   = ts;
            while (q != tokens.begin())
            {
                auto colon = std::prev(q);
                if (colon->token != Token::ScopeResolution)
                {
                    break;
                }
                if (colon == tokens.begin())
                {
                    abs = true;
                    break;
                }
                auto prev = std::prev(colon);
                if (prev->token != Token::Identifier)
                {
                    abs = true;
                    break;
                }
                if (auto d = decode(source.copy(prev->range)))
                {
                    tchain.push_back(*d);
                }
                else
                {
                    tchain.clear();
                    break;
                }
                q = prev;
            }
            if (tchain.empty())
            {
                continue;
            }
            std::ranges::reverse(tchain);
            auto found = qualified_lookup(
                simple_namespace_region ? evidence_scope : f.scope,
                tchain,
                start + 1,
                abs
            );
            if (found.status != Status::Valid || found.symbols.size() != 1)
            {
                continue;
            }
            auto                            sym = found.symbols.front();
            std::vector<templates::ArgKind> pkinds;
            bool                            last_pack = false;
            auto load_ast_params = [&](std::vector<AstTemplateParam> const& ps)
            {
                pkinds.reserve(ps.size());
                for (auto& p : ps)
                {
                    pkinds.push_back(p.kind);
                }
                last_pack = !ps.empty() && ps.back().pack;
            };
            if (auto it_ct = ast_class_templates_.find(sym);
                it_ct != ast_class_templates_.end())
            {
                load_ast_params(it_ct->second.params);
            }
            else if (
                auto it_at = ast_alias_templates_.find(sym);
                it_at != ast_alias_templates_.end()
            )
            {
                load_ast_params(it_at->second.params);
            }
            else if (
                auto it_ft = ast_function_templates_.find(sym);
                it_ft != ast_function_templates_.end()
            )
            {
                load_ast_params(it_ft->second.params);
            }
            else if (
                record_templates_.contains(sym)
                || unary_alias_templates_.contains(sym)
                || variable_templates_.contains(sym) || concepts_.contains(sym)
            )
            {
                NodeId orig = scopes_.get(sym).syntax;
                if (orig)
                {
                    FileId pfile = graph_->info(orig).file;
                    Tree   ptree(*graph_, pfile, opt_.max_region_nodes);
                    if (auto phead = ptree.direct(orig, "template-head"))
                    {
                        try
                        {
                            load_ast_params(
                                parse_ast_template_params(ptree, phead)
                            );
                        }
                        catch (...)
                        {}
                    }
                }
            }
            if (pkinds.empty())
            {
                continue;
            }
            auto        arg_q     = std::next(ts, 2);
            auto        seg_start = arg_q;
            std::size_t arg_idx   = 0;
            int         ang = 0, par = 0, brk = 0;
            auto        record_seg = [&](auto seg_end)
            {
                if (seg_start < seg_end
                    && (arg_idx < pkinds.size() || last_pack))
                {
                    auto pi = std::min(arg_idx, pkinds.size() - 1);
                    if (pkinds[pi] == templates::ArgKind::Value)
                    {
                        nttp_arg_spans.emplace(
                            seg_start->range.begin,
                            std::prev(seg_end)->range.end()
                        );
                    }
                }
            };
            for (; arg_q < end; ++arg_q)
            {
                auto atk = arg_q->token;
                if (atk == Token::LeftParen)
                {
                    ++par;
                    continue;
                }
                if (atk == Token::RightParen)
                {
                    if (par)
                    {
                        --par;
                    }
                    continue;
                }
                if (atk == Token::LeftBracket)
                {
                    ++brk;
                    continue;
                }
                if (atk == Token::RightBracket)
                {
                    if (brk)
                    {
                        --brk;
                    }
                    continue;
                }
                if (par == 0 && brk == 0)
                {
                    if (atk == Token::Less && arg_q != ts
                        && std::prev(arg_q)->token == Token::Identifier)
                    {
                        ++ang;
                        continue;
                    }
                    if (atk == Token::Greater)
                    {
                        if (ang > 0)
                        {
                            --ang;
                            continue;
                        }
                        record_seg(arg_q);
                        break;
                    }
                    if (atk == Token::ShiftRight)
                    {
                        if (ang >= 2)
                        {
                            ang -= 2;
                            continue;
                        }
                        record_seg(arg_q);
                        break;
                    }
                    if (ang == 0 && atk == Token::Comma)
                    {
                        record_seg(arg_q);
                        ++arg_idx;
                        seg_start = std::next(arg_q);
                        continue;
                    }
                }
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("template-argument")
                || node.count < 2)
            {
                continue;
            }
            if (nttp_arg_spans.contains({node.range.begin, node.range.end()}))
            {
                pg::Index expr_alt = pg::none;
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(a).rule];
                    if (rule.size == 1
                        && cfg::rhs[rule.offset]
                               == grammar_symbol("constant-expression"))
                    {
                        expr_alt = a;
                        break;
                    }
                }
                if (expr_alt != pg::none)
                {
                    choices.push_back({j, expr_alt});
                    continue;
                }
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (ts == tokens.end() || ts == end)
            {
                continue;
            }
            bool single_ident =
                (ts->token == Token::Identifier && ts->range == node.range);
            bool proven = false, template_proven = false, value_proven = false;
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                if (facts[i] != pg::Evidence::Proven)
                {
                    continue;
                }
                if (conditions[i].range == node.range)
                {
                    if (conditions[i].kind == cfg::Predicate::TypeName)
                    {
                        proven = true;
                    }
                    if (conditions[i].kind == cfg::Predicate::TemplateName)
                    {
                        template_proven = true;
                    }
                    if (conditions[i].kind == cfg::Predicate::ValueName)
                    {
                        value_proven = true;
                    }
                }
            }
            if (!proven && single_ident && template_proven)
            {
                if (auto nm = decode(source.copy(node.range)))
                {
                    bool is_tt = false;
                    if (auto a = tt_names.find(*nm);
                        a != tt_names.end()
                        && a->second.end() < node.range.begin)
                    {
                        is_tt = true;
                    }
                    else if (
                        auto a = variable_tt_names.find(*nm);
                        a != variable_tt_names.end()
                        && a->second.end() < node.range.begin
                    )
                    {
                        is_tt = true;
                    }
                    else if (
                        auto a = concept_tt_names.find(*nm);
                        a != concept_tt_names.end()
                        && a->second.end() < node.range.begin
                    )
                    {
                        is_tt = true;
                    }
                    else
                    {
                        auto found = lookup(f.scope, *nm, start + 1);
                        if (found.status == Status::Valid
                            && found.symbols.size() == 1
                            && (unary_alias_templates_.contains(
                                    found.symbols.front()
                                )
                                || ast_alias_templates_.contains(
                                    found.symbols.front()
                                )
                                || record_templates_.contains(
                                    found.symbols.front()
                                )
                                || ast_class_templates_.contains(
                                    found.symbols.front()
                                )
                                || concepts_.contains(found.symbols.front())
                                || variable_templates_.contains(
                                    found.symbols.front()
                                )))
                        {
                            is_tt = true;
                        }
                    }
                    if (is_tt)
                    {
                        pg::Index chosen = pg::none;
                        for (auto a = node.first; a != pg::none;
                             a      = it->forest->alternative(a).next)
                        {
                            auto rule =
                                cfg::rules[it->forest->alternative(a).rule];
                            if (rule.size == 1
                                && cfg::rhs[rule.offset]
                                       == grammar_symbol("template-argument-name"))
                            {
                                if (chosen != pg::none)
                                {
                                    chosen = pg::none;
                                    break;
                                }
                                chosen = a;
                            }
                        }
                        if (chosen != pg::none)
                        {
                            choices.push_back({j, chosen});
                        }
                    }
                }
                continue;
            }
            if (!proven && !value_proven)
            {
                // Self-referential CRTP template argument like `class iota_view
                // : public view_interface<iota_view<T>>`
                if (!region_class_name.empty() && std::distance(ts, end) >= 4
                    && ts->token == Token::Identifier
                    && std::next(ts)->token == Token::Less
                    && (std::prev(end)->token == Token::Greater
                        || std::prev(end)->token == Token::ShiftRight)
                    && source.copy(ts->range) == region_class_name)
                {
                    proven = true;
                }
                // C++ [temp.arg]/2: disambiguate multi-token type-ids
                // (`typename X::Y`, `const T`, `T&`, `T&&`, `T*`, `T[]`,
                // `T[N]`, `ns::Foo<T>`, builtin types).
                auto is_builtin_type_tok = [](Token tk)
                {
                    return tk == Token::KwVoid || tk == Token::KwBool
                           || tk == Token::KwChar || tk == Token::KwChar8T
                           || tk == Token::KwChar16T || tk == Token::KwChar32T
                           || tk == Token::KwWcharT || tk == Token::KwShort
                           || tk == Token::KwInt || tk == Token::KwLong
                           || tk == Token::KwSigned || tk == Token::KwUnsigned
                           || tk == Token::KwFloat || tk == Token::KwDouble
                           || tk == Token::KwAuto;
                };
                bool has_paren = false;
                {
                    int ang = 0;
                    for (auto q = ts; q != end; ++q)
                    {
                        if (q->token == Token::Less && q != ts
                            && std::prev(q)->token == Token::Identifier)
                        {
                            ++ang;
                        }
                        else if (
                            ang > 0
                            && (q->token == Token::Greater
                                || q->token == Token::ShiftRight)
                        )
                        {
                            ang = std::max(
                                0,
                                ang - (q->token == Token::ShiftRight ? 2 : 1)
                            );
                        }
                        else if (ang == 0 && q->token == Token::LeftParen)
                        {
                            has_paren = true;
                            break;
                        }
                    }
                }
                if (ts->token == Token::KwTypename
                    || ts->token == Token::KwDecltype)
                {
                    proven = true;
                }
                else if (
                    !has_paren
                    && (ts->token == Token::KwConst
                        || ts->token == Token::KwVolatile
                        || is_builtin_type_tok(ts->token))
                )
                {
                    proven = true;
                }
                else if (!has_paren)
                {
                    // Check for a type/alias template-id
                    // `[::][ns::...]Tmpl<...>`
                    {
                        auto q = ts;
                        while (q != end
                               && (q->token == Token::KwConst
                                   || q->token == Token::KwVolatile))
                        {
                            ++q;
                        }
                        bool abs =
                            (q != end && q->token == Token::ScopeResolution);
                        if (abs)
                        {
                            ++q;
                        }
                        std::vector<std::string> tchain;
                        while (q != end && q->token == Token::Identifier)
                        {
                            auto d = decode(source.copy(q->range));
                            if (!d)
                            {
                                tchain.clear();
                                break;
                            }
                            tchain.push_back(std::move(*d));
                            ++q;
                            if (q != end && q->token == Token::ScopeResolution)
                            {
                                ++q;
                                continue;
                            }
                            break;
                        }
                        if (!tchain.empty() && q != end
                            && q->token == Token::Less)
                        {
                            int  ang = 1, par = 0, brk = 0;
                            auto r = std::next(q);
                            for (; r != end && ang > 0; ++r)
                            {
                                if (r->token == Token::LeftParen)
                                {
                                    ++par;
                                }
                                else if (r->token == Token::RightParen && par)
                                {
                                    --par;
                                }
                                else if (r->token == Token::LeftBracket)
                                {
                                    ++brk;
                                }
                                else if (r->token == Token::RightBracket && brk)
                                {
                                    --brk;
                                }
                                else if (par == 0 && brk == 0)
                                {
                                    if (r->token == Token::Less)
                                    {
                                        ++ang;
                                    }
                                    else if (r->token == Token::Greater)
                                    {
                                        --ang;
                                    }
                                    else if (r->token == Token::ShiftRight)
                                    {
                                        ang = std::max(0, ang - 2);
                                    }
                                }
                            }
                            if (ang == 0)
                            {
                                bool only_decl_suffix = true;
                                int  bdepth           = 0;
                                for (auto sq = r; sq != end; ++sq)
                                {
                                    if (sq->token == Token::LeftBracket)
                                    {
                                        ++bdepth;
                                        continue;
                                    }
                                    if (sq->token == Token::RightBracket)
                                    {
                                        if (bdepth > 0)
                                        {
                                            --bdepth;
                                        }
                                        else
                                        {
                                            only_decl_suffix = false;
                                            break;
                                        }
                                        continue;
                                    }
                                    if (bdepth > 0)
                                    {
                                        continue;
                                    }
                                    auto sp = source.copy(sq->range);
                                    if (sq->token == Token::Star || sp == "&"
                                        || sp == "&&"
                                        || sq->token == Token::KwConst
                                        || sq->token == Token::KwVolatile
                                        || sq->token == Token::Ellipsis)
                                    {
                                        continue;
                                    }
                                    only_decl_suffix = false;
                                    break;
                                }
                                if (only_decl_suffix && bdepth == 0)
                                {
                                    auto found = qualified_lookup(
                                        f.scope,
                                        tchain,
                                        start + 1,
                                        abs
                                    );
                                    if (found.status == Status::Valid
                                        && found.symbols.size() == 1)
                                    {
                                        auto tid_sym = found.symbols.front();
                                        if (record_templates_.contains(tid_sym)
                                            || ast_class_templates_.contains(
                                                tid_sym
                                            )
                                            || unary_alias_templates_.contains(
                                                tid_sym
                                            )
                                            || ast_alias_templates_.contains(
                                                tid_sym
                                            ))
                                        {
                                            proven = true;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // Check if a leading TypeName condition is Proven and the
                    // trailing tokens are declarator modifiers (`*`, `&`, `&&`,
                    // `const`, `volatile`, `[...]`, `...`)
                    auto core_start = ts;
                    while (core_start != end
                           && (core_start->token == Token::KwConst
                               || core_start->token == Token::KwVolatile))
                    {
                        ++core_start;
                    }
                    for (std::size_t i = 0; i < conditions.size() && !proven;
                         ++i)
                    {
                        if (conditions[i].kind != cfg::Predicate::TypeName
                            || facts[i] != pg::Evidence::Proven)
                        {
                            continue;
                        }
                        if (core_start != end
                            && conditions[i].range.begin
                                   >= core_start->range.begin
                            && conditions[i].range.end() <= node.range.end())
                        {
                            auto after = std::lower_bound(
                                ts,
                                end,
                                conditions[i].range.end(),
                                [](auto& t, auto b)
                                {
                                    return t.range.begin < b;
                                }
                            );
                            bool only_decl_suffix = true;
                            int  bdepth           = 0;
                            for (auto q = after; q != end; ++q)
                            {
                                if (q->token == Token::LeftBracket)
                                {
                                    ++bdepth;
                                    continue;
                                }
                                if (q->token == Token::RightBracket)
                                {
                                    if (bdepth > 0)
                                    {
                                        --bdepth;
                                    }
                                    else
                                    {
                                        only_decl_suffix = false;
                                        break;
                                    }
                                    continue;
                                }
                                if (bdepth > 0)
                                {
                                    continue;
                                }
                                auto sp = source.copy(q->range);
                                if (q->token == Token::Star || sp == "&"
                                    || sp == "&&" || q->token == Token::KwConst
                                    || q->token == Token::KwVolatile
                                    || q->token == Token::Ellipsis)
                                {
                                    continue;
                                }
                                only_decl_suffix = false;
                                break;
                            }
                            if (only_decl_suffix && bdepth == 0)
                            {
                                proven = true;
                            }
                        }
                    }
                }
            }
            if (!proven)
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset] == grammar_symbol("type-id"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Intermediate
                || node.symbol != grammar_symbol("template-argument-list")
                || node.count < 2)
            {
                continue;
            }
            pg::Index   non_empty       = pg::none;
            std::size_t non_empty_count = 0;
            bool        has_empty = false, all_ell = true;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto& alt = it->forest->alternative(a);
                if (alt.right == pg::none
                    || nodes[alt.right].kind != pg::ForestKind::Symbol
                    || nodes[alt.right].symbol != grammar_symbol("$?Ellipsis"))
                {
                    all_ell = false;
                    break;
                }
                if (nodes[alt.right].range.length > 0)
                {
                    non_empty = a;
                    ++non_empty_count;
                }
                else
                {
                    has_empty = true;
                }
            }
            if (all_ell && has_empty && non_empty_count == 1
                && non_empty != pg::none)
            {
                choices.push_back({j, non_empty});
            }
        }
        if (it->forest->contains("explicit-instantiation")
            && trim(prefix).starts_with("template"))
        {
            for (pg::Index j = 0; j < nodes.size(); ++j)
            {
                auto& node = nodes[j];
                if (node.kind != pg::ForestKind::Symbol
                    || node.symbol != grammar_symbol("simple-declaration")
                    || node.count < 2)
                {
                    continue;
                }
                auto ts = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.begin,
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                auto end = std::lower_bound(
                    tokens.begin(),
                    tokens.end(),
                    node.range.end(),
                    [](auto& t, auto b)
                    {
                        return t.range.begin < b;
                    }
                );
                if (end - ts < 5 || ts == tokens.begin()
                    || std::prev(ts)->token != Token::KwTemplate
                    || (ts->token != Token::KwClass
                        && ts->token != Token::KwStruct
                        && ts->token != Token::KwUnion)
                    || std::prev(end)->token != Token::Semicolon
                    || std::prev(end, 2)->token != Token::Greater)
                {
                    continue;
                }
                bool qualified = false;
                auto q         = std::next(ts);
                while (end - q >= 4 && q->token == Token::Identifier
                       && std::next(q)->token == Token::ScopeResolution)
                {
                    qualified = true;
                    q += 2;
                }
                if (!qualified || q->token != Token::Identifier
                    || std::next(q)->token != Token::Less)
                {
                    continue;
                }
                pg::Index choice = pg::none;
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(a).rule];
                    if (rule.size == 3
                        && cfg::rhs[rule.offset + 1]
                               == grammar_symbol("standalone-type-declaration"))
                    {
                        if (choice != pg::none)
                        {
                            choice = pg::none;
                            break;
                        }
                        choice = a;
                    }
                }
                if (choice != pg::none)
                {
                    choices.push_back({j, choice});
                }
            }
        }
        auto final_class_declaration = [&](auto ts, auto end)
        {
            if (end - ts < 6
                || (ts->token != Token::KwClass && ts->token != Token::KwStruct)
                || std::next(ts)->token != Token::Identifier
                || std::next(ts, 2)->token != Token::Identifier
                || source.copy(std::next(ts, 2)->range) != "final"
                || std::next(ts, 3)->token != Token::LeftBrace
                || std::prev(end)->token != Token::Semicolon)
            {
                return false;
            }
            unsigned depth = 0;
            for (auto q = std::next(ts, 3); q != end; ++q)
            {
                if (q->token == Token::LeftBrace)
                {
                    ++depth;
                }
                else if (q->token == Token::RightBrace)
                {
                    if (!depth)
                    {
                        return false;
                    }
                    if (!--depth)
                    {
                        return std::next(q) == std::prev(end);
                    }
                }
            }
            return false;
        };
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("simple-declaration")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (!final_class_declaration(ts, end))
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 3
                    && cfg::rhs[rule.offset + 1]
                           == grammar_symbol("standalone-type-declaration"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = a;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("declaration-seq")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (ts != end && ts->token == Token::KwConstexpr)
            {
                ++ts;
            }
            if (!final_class_declaration(ts, end)
                && (std::distance(ts, end) != 5
                    || (ts->token != Token::KwInt && ts->token != Token::KwFloat
                        && ts->token != Token::KwDouble)
                    || std::next(ts)->token != Token::Identifier
                    || std::next(ts, 2)->token != Token::LeftBrace
                    || std::next(ts, 3)->token != Token::RightBrace
                    || std::next(ts, 4)->token != Token::Semicolon))
            {
                continue;
            }
            pg::Index chosen = pg::none;
            for (auto alt = node.first; alt != pg::none;
                 alt      = it->forest->alternative(alt).next)
            {
                auto rule = cfg::rules[it->forest->alternative(alt).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset] == grammar_symbol("declaration"))
                {
                    if (chosen != pg::none)
                    {
                        chosen = pg::none;
                        break;
                    }
                    chosen = alt;
                }
            }
            if (chosen != pg::none)
            {
                choices.push_back({j, chosen});
            }
        }
        // Disambiguate `alignment-specifier`: `alignas(nofun-type-id)` vs
        // `alignas(constant-expression)`.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("alignment-specifier")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& x, auto b)
                {
                    return x.range.begin < b;
                }
            );
            if (std::distance(ts, end) < 4 || ts->token != Token::KwAlignas
                || std::next(ts)->token != Token::LeftParen
                || std::prev(end)->token != Token::RightParen)
            {
                continue;
            }
            auto first = std::next(ts, 2), last = std::prev(end, 2);
            bool is_type = false;
            for (std::size_t i = 0; i < conditions.size(); ++i)
            {
                if (conditions[i].kind == cfg::Predicate::TypeName
                    && facts[i] == pg::Evidence::Proven
                    && conditions[i].range.begin >= first->range.begin
                    && conditions[i].range.end() <= last->range.end())
                {
                    if (conditions[i].range.begin == first->range.begin
                        && conditions[i].range.end() == last->range.end())
                    {
                        is_type = true;
                        break;
                    }
                }
            }
            if (!is_type && first == last
                && (first->token == Token::KwBool
                    || first->token == Token::KwChar
                    || first->token == Token::KwShort
                    || first->token == Token::KwInt
                    || first->token == Token::KwLong
                    || first->token == Token::KwFloat
                    || first->token == Token::KwDouble))
            {
                is_type = true;
            }
            pg::Index type_alt = pg::none, expr_alt = pg::none;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                for (std::uint16_t ri = 0; ri < rule.size; ++ri)
                {
                    if (cfg::rhs[rule.offset + ri]
                        == grammar_symbol("nofun-type-id"))
                    {
                        type_alt = a;
                    }
                    if (cfg::rhs[rule.offset + ri]
                        == grammar_symbol("constant-expression"))
                    {
                        expr_alt = a;
                    }
                }
            }
            if (is_type && type_alt != pg::none)
            {
                choices.push_back({j, type_alt});
            }
            else if (!is_type && expr_alt != pg::none)
            {
                choices.push_back({j, expr_alt});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("$+member-entry") || node.count < 2)
            {
                continue;
            }
            pg::Index non_empty     = pg::none;
            bool      has_lone_semi = false;
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto& alt       = it->forest->alternative(a);
                auto  rule      = cfg::rules[alt.rule];
                bool  lone_semi = false;
                if (rule.size == 2 && alt.right != pg::none
                    && nodes[alt.right].range.length == 1)
                {
                    auto rt = std::lower_bound(
                        tokens.begin(),
                        tokens.end(),
                        nodes[alt.right].range.begin,
                        [](auto& t, auto b)
                        {
                            return t.range.begin < b;
                        }
                    );
                    if (rt != tokens.end() && rt->token == Token::Semicolon
                        && rt->range == nodes[alt.right].range)
                    {
                        lone_semi = true;
                    }
                }
                if (lone_semi)
                {
                    has_lone_semi = true;
                }
                else
                {
                    if (non_empty != pg::none)
                    {
                        non_empty = pg::none;
                    }
                    else
                    {
                        non_empty = a;
                    }
                }
            }
            if (has_lone_semi && non_empty != pg::none)
            {
                choices.push_back({j, non_empty});
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("noptr-declarator")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto q = ts;
            while (q < end
                   && (q->token == Token::ScopeResolution
                       || q->token == Token::Identifier))
            {
                ++q;
            }
            if (end - q >= 4 && q[0].token == Token::KwOperator
                && (q[1].token == Token::KwNew || q[1].token == Token::KwDelete)
                && q[2].token == Token::LeftBracket
                && q[3].token == Token::RightBracket)
            {
                if ((end - q != 4) && q[4].token != Token::LeftBracket)
                {
                    continue;
                }
                pg::Index chosen = pg::none;
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(a).rule];
                    if (rule.size >= 1
                        && cfg::rhs[rule.offset] == grammar_symbol("declarator-id"))
                    {
                        if (chosen != pg::none)
                        {
                            chosen = pg::none;
                            break;
                        }
                        chosen = a;
                    }
                }
                if (chosen != pg::none)
                {
                    choices.push_back({j, chosen});
                }
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("mem-initializer-id")
                || node.count < 2)
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (ts == tokens.end())
            {
                continue;
            }
            if (ts->token == Token::Identifier && ts->range == node.range)
            {
                pg::Index chosen = pg::none;
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(a).rule];
                    if (rule.size == 2
                        && cfg::rhs[rule.offset + 1] == grammar_symbol("@id"))
                    {
                        if (chosen != pg::none)
                        {
                            chosen = pg::none;
                            break;
                        }
                        chosen = a;
                    }
                }
                if (chosen != pg::none)
                {
                    choices.push_back({j, chosen});
                }
            }
            else if (ts->range != node.range)
            {
                pg::Index chosen = pg::none;
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    auto rule = cfg::rules[it->forest->alternative(a).rule];
                    if (rule.size == 1
                        && cfg::rhs[rule.offset]
                               == grammar_symbol("class-or-decltype"))
                    {
                        if (chosen != pg::none)
                        {
                            chosen = pg::none;
                            break;
                        }
                        chosen = a;
                    }
                }
                if (chosen != pg::none)
                {
                    choices.push_back({j, chosen});
                }
            }
        }
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("function-definition"))
            {
                continue;
            }
            auto ts = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.begin,
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            auto end = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            bool has_paren = false;
            for (auto q = ts; q != end; ++q)
            {
                auto tk = q->token;
                if (tk == Token::KwAlignas || tk == Token::KwDecltype
                    || tk == Token::KwExplicit || tk == Token::KwNoexcept)
                {
                    if (std::next(q) != end
                        && std::next(q)->token == Token::LeftParen)
                    {
                        q += 2;
                        int pd = 1;
                        while (q != end && pd > 0)
                        {
                            if (q->token == Token::LeftParen)
                            {
                                ++pd;
                            }
                            else if (q->token == Token::RightParen)
                            {
                                --pd;
                            }
                            if (pd > 0)
                            {
                                ++q;
                            }
                        }
                        if (q == end)
                        {
                            break;
                        }
                    }
                    continue;
                }
                if (tk == Token::LeftBracket)
                {
                    ++q;
                    int bd = 1;
                    while (q != end && bd > 0)
                    {
                        if (q->token == Token::LeftBracket)
                        {
                            ++bd;
                        }
                        else if (q->token == Token::RightBracket)
                        {
                            --bd;
                        }
                        if (bd > 0)
                        {
                            ++q;
                        }
                    }
                    if (q == end)
                    {
                        break;
                    }
                    continue;
                }
                if (tk == Token::KwOperator)
                {
                    if (std::next(q) != end)
                    {
                        ++q;
                        if (q->token == Token::LeftParen && std::next(q) != end
                            && std::next(q)->token == Token::RightParen)
                        {
                            ++q;
                        }
                    }
                    continue;
                }
                if (tk == Token::LeftParen)
                {
                    // A parenthesized pointer name followed by a parameter
                    // clause declares an object. Its braces initialize that
                    // object, even when the return type is trailing.
                    if (end - q >= 5 && q[1].token == Token::Star
                        && q[2].token == Token::Identifier
                        && q[3].token == Token::RightParen
                        && q[4].token == Token::LeftParen)
                    {
                        break;
                    }
                    has_paren = true;
                    break;
                }
                if (tk == Token::LeftBrace || tk == Token::Assign
                    || tk == Token::Semicolon)
                {
                    break;
                }
            }
            if (!has_paren)
            {
                for (auto a = node.first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    refuted.push_back({j, a});
                }
            }
        }
        // [except.spec]/1: `noexcept` immediately followed by `(` in a
        // `noexcept-specifier` is always `noexcept(constant-expression)`,
        // never bare `noexcept` followed by a parameter list or paren
        // initializer.
        for (pg::Index j = 0; j < nodes.size(); ++j)
        {
            auto& node = nodes[j];
            if (node.kind != pg::ForestKind::Symbol
                || node.symbol != grammar_symbol("noexcept-specifier"))
            {
                continue;
            }
            auto next_tok = std::lower_bound(
                tokens.begin(),
                tokens.end(),
                node.range.end(),
                [](auto& t, auto b)
                {
                    return t.range.begin < b;
                }
            );
            if (next_tok == tokens.end() || next_tok->token != Token::LeftParen)
            {
                continue;
            }
            for (auto a = node.first; a != pg::none;
                 a      = it->forest->alternative(a).next)
            {
                auto rule = cfg::rules[it->forest->alternative(a).rule];
                if (rule.size == 1
                    && cfg::rhs[rule.offset] == grammar_symbol("KwNoexcept"))
                {
                    refuted.push_back({j, a});
                }
            }
        }
        // Convert selections into refutations of competing alternatives so a
        // disambiguation on a pruned/losing subtree never fails the root check.
        if (!choices.empty())
        {
            std::map<pg::Index, pg::Index> unique_choices;
            for (auto [ni, ai] : choices)
            {
                auto [cit, ins] = unique_choices.emplace(ni, ai);
                if (!ins && cit->second != ai)
                {
                    cit->second = pg::none;
                }
            }
            for (auto [ni, ai] : unique_choices)
            {
                if (ai == pg::none)
                {
                    continue;
                }
                for (auto a = nodes[ni].first; a != pg::none;
                     a      = it->forest->alternative(a).next)
                {
                    if (a != ai)
                    {
                        refuted.push_back({ni, a});
                    }
                }
            }
            choices.clear();
        }
        std::ranges::sort(refuted);
        refuted.erase(
            std::unique(refuted.begin(), refuted.end()),
            refuted.end()
        );
        if (!any && choices.empty() && refuted.empty())
        {
            return false;
        }
        try
        {
            auto state = parser.resolve(anchor, facts, choices, refuted);
            return state == pg::Resolution::Unique;
        }
        catch (std::invalid_argument const&)
        {
            if (choices.empty())
            {
                throw;
            }
            return false;
        }
    }

    Session::ReflectionView Session::inspect_reflection(vm::MetaValue v) const
    {
        if (!sealed_)
        {
            fail(
                Error::Conflict,
                "reflection inspection requires sealed semantics"
            );
        }
        if (v.owner != reflection_owner_ || !v.slot
            || v.slot > reflection_values_.size())
        {
            fail(Error::Type, "foreign reflection inspection");
        }
        auto& r = reflection_values_[v.slot - 1];
        return {
            r.type,
            r.symbol,
            r.kind == ReflectKind::Type,
            r.kind == ReflectKind::GlobalScope,
            r.kind == ReflectKind::Base,
            r.kind == ReflectKind::Method,
            r.sub_index
        };
    }

    vm::MetaSequence Session::members_of(
        vm::MetaValue parent,
        AccessContext ctx
    )
    {
        if (parent.owner != reflection_owner_ || !parent.slot
            || parent.slot > reflection_values_.size())
        {
            fail(Error::Type, "foreign reflection in members_of");
        }
        auto seq = collect_meta_sequence_internal(
            reflection_values_[parent.slot - 1],
            NativeMetaSpecial::MembersOf,
            ctx
        );
        std::vector<vm::MetaValue> out;
        out.reserve(seq.size());
        for (auto& r : seq)
        {
            out.push_back(intern_reflection(r));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(out),
            opt_.max_region_nodes
        );
    }

    vm::MetaSequence Session::nonstatic_data_members_of(
        TypeId        type,
        AccessContext ctx
    )
    {
        auto seq = collect_meta_sequence_internal(
            {ReflectKind::Type, type},
            NativeMetaSpecial::NonstaticDataMembersOf,
            ctx
        );
        std::vector<vm::MetaValue> out;
        out.reserve(seq.size());
        for (auto& r : seq)
        {
            out.push_back(intern_reflection(r));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(out),
            opt_.max_region_nodes
        );
    }

    vm::MetaSequence Session::bases_of(TypeId type, AccessContext ctx)
    {
        auto seq = collect_meta_sequence_internal(
            {ReflectKind::Type, type},
            NativeMetaSpecial::BasesOf,
            ctx
        );
        std::vector<vm::MetaValue> out;
        out.reserve(seq.size());
        for (auto& r : seq)
        {
            out.push_back(intern_reflection(r));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(out),
            opt_.max_region_nodes
        );
    }

    vm::MetaSequence Session::member_functions_of(
        TypeId        type,
        AccessContext ctx
    )
    {
        auto seq = collect_meta_sequence_internal(
            {ReflectKind::Type, type},
            NativeMetaSpecial::MemberFunctionsOf,
            ctx
        );
        std::vector<vm::MetaValue> out;
        out.reserve(seq.size());
        for (auto& r : seq)
        {
            out.push_back(intern_reflection(r));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(out),
            opt_.max_region_nodes
        );
    }

    vm::MetaSequence Session::template_arguments_of(vm::MetaValue spec)
    {
        if (spec.owner != reflection_owner_ || !spec.slot
            || spec.slot > reflection_values_.size())
        {
            fail(Error::Type, "foreign reflection in template_arguments_of");
        }
        auto seq = collect_meta_sequence_internal(
            reflection_values_[spec.slot - 1],
            NativeMetaSpecial::TemplateArgumentsOf,
            {}
        );
        std::vector<vm::MetaValue> out;
        out.reserve(seq.size());
        for (auto& r : seq)
        {
            out.push_back(intern_reflection(r));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(out),
            opt_.max_region_nodes
        );
    }

    vm::MetaValue Session::define_aggregate(
        TypeId                          incomplete_record,
        std::span<DataMemberSpec const> specs
    )
    {
        if (sealed_)
        {
            fail(
                Error::Conflict,
                "define_aggregate cannot mutate sealed semantics"
            );
        }
        auto& t = types_.get(incomplete_record);
        if (t.kind != TypeKind::Record || types_.record(incomplete_record))
        {
            fail(
                Error::Type,
                "define_aggregate requires an incomplete class type"
            );
        }
        std::vector<RecordMember> fields;
        fields.reserve(specs.size());
        auto file         = graph_->info(t.entity).file;
        auto parent_scope = files_.at(file).scope;
        auto mscope       = scopes_.create(file, parent_scope, true);
        for (auto& s : specs)
        {
            auto field_node = graph_->create(ast::NodeKind::FieldDeclaration);
            raw_publish(
                field_node,
                st::Field(st::Facet::SyntaxClosed),
                st::Value::boolean(true)
            );
            raw_publish(field_node, InstanceOrigin, st::Value::node(t.entity));
            auto sym = scopes_.declare(
                mscope,
                {s.name, NameKind::Variable, s.type, field_node, file, 0}
            );
            data_members_.insert(sym);
            reflected_fields_.emplace(
                sym,
                ReflectedField{incomplete_record, s.access, false}
            );
            reflected_record_order_[t.entity].push_back(sym);
            fields.push_back(
                {s.name, s.type, field_node, s.access, 0, s.explicit_alignment}
            );
            publish_type(field_node, s.type);
        }
        auto& layout =
            types_.define_record(incomplete_record, false, std::move(fields));
        reflected_record_order_.try_emplace(t.entity);
        nominal_scopes_.emplace(t.entity, mscope);
        reflected_class_scopes_.emplace(mscope, incomplete_record);
        scopes_.complete_class(mscope);
        scopes_.close(mscope);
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
        if (layout.abi_known)
        {
            publish(t.entity, RecordSize, st::Value::u64(layout.layout.size));
            publish(
                t.entity,
                RecordAlignment,
                st::Value::u64(layout.layout.alignment)
            );
        }
        return intern_reflection({ReflectKind::Type, incomplete_record});
    }

    std::size_t Session::define_static_array(
        TypeId                   element_type,
        std::span<Integer const> values
    )
    {
        if (!types_.integral(element_type))
        {
            fail(
                Error::Type,
                "define_static_array requires integral element type"
            );
        }
        auto                 fmt = types_.integral(element_type)->format;
        std::vector<Integer> copy;
        copy.reserve(values.size());
        for (auto v : values)
        {
            copy.push_back(v.cast(fmt));
        }
        auto id = static_arrays_.size();
        static_arrays_.push_back(std::move(copy));
        return id;
    }

    vm::MetaSequence Session::inspect_sequence(
        TypeId           type,
        MetaSequenceKind kind
    )
    {
        if (!sealed_)
        {
            fail(
                Error::Conflict,
                "reflection sequence requires sealed semantics"
            );
        }
        if (kind == MetaSequenceKind::AllMembers)
        {
            return members_of(reflect_type(type), {AccessMode::Unchecked});
        }
        if (kind == MetaSequenceKind::Bases)
        {
            return bases_of(type, {AccessMode::Unchecked});
        }
        if (kind == MetaSequenceKind::MemberFunctions)
        {
            return member_functions_of(type, {AccessMode::Unchecked});
        }
        if (kind == MetaSequenceKind::TemplateArguments)
        {
            return template_arguments_of(reflect_type(type));
        }
        auto&                        t     = types_.get(type);
        std::vector<SymbolId> const* order = nullptr;
        if (kind == MetaSequenceKind::PublicDataMembers
            || kind == MetaSequenceKind::DeclaredDataMembers)
        {
            if (t.kind != TypeKind::Record)
            {
                fail(Error::Type, "member sequence requires class type");
            }
            auto* rec = types_.record(type);
            auto  it  = reflected_record_order_.find(t.entity);
            if (!rec || it == reflected_record_order_.end())
            {
                fail(
                    Error::Unsupported,
                    "member sequence requires completed indexed record"
                );
            }
            if (it->second.size() != rec->members.size())
            {
                fail(Error::Conflict, "incomplete member sequence index");
            }
            order = &it->second;
        }
        else if (kind == MetaSequenceKind::Enumerators)
        {
            if (t.kind != TypeKind::Enum)
            {
                fail(
                    Error::Type,
                    "enumerator sequence requires enumeration type"
                );
            }
            auto it = reflected_enum_order_.find(t.entity);
            if (it == reflected_enum_order_.end())
            {
                fail(Error::Unsupported, "enumeration definition unavailable");
            }
            order = &it->second;
        }
        else
        {
            fail(Error::Type, "unknown meta sequence kind");
        }
        if (order->size() > opt_.max_region_nodes)
        {
            fail(Error::Budget, "meta sequence budget");
        }
        std::vector<vm::MetaValue> result;
        result.reserve(order->size());
        for (auto sym : *order)
        {
            if (stop_.stop_requested())
            {
                fail(Error::Cancelled, "reflection sequence cancelled");
            }
            if (kind == MetaSequenceKind::PublicDataMembers
                && reflected_fields_.at(sym).access != Access::Public)
            {
                continue;
            }
            result.push_back(intern_reflection({ReflectKind::Entity, {}, sym}));
        }
        return vm::MetaSequence(
            reflection_owner_,
            std::move(result),
            opt_.max_region_nodes
        );
    }

    std::map<std::uint32_t, std::pair<TypeId, std::uint32_t>> Session::
        abi_dispatch_thunks() const
    {
        std::map<std::uint32_t, std::pair<TypeId, std::uint32_t>> out;
        for (auto owner : polymorphic_types_)
        {
            std::uint32_t index = 0;
            for (auto& m : abi_virtual_methods(owner))
            {
                if (m.dispatch != vm::invalid)
                {
                    out[m.dispatch] = {owner, index};
                }
                ++index;
            }
        }
        return out;
    }

    VTableLayout Session::compute_vtable_layout(TypeId record) const
    {
        auto* def = types_.record(record);
        if (!def)
        {
            fail(Error::Type, "vtable layout requires complete record type");
        }
        auto        entity = types_.get(record).entity;
        std::string rname  = reflection_identifier({ReflectKind::Type, record});
        if (rname.empty())
        {
            rname = "R" + std::to_string(entity.slot);
        }
        VTableLayout vt;
        vt.record        = record;
        vt.vtable_symbol = light::npabi::VTableSymbol(rname);
        vt.vptr_offset   = 0;
        for (auto& b : def->bases)
        {
            auto* br = types_.record(b.type);
            if (br && br->has_vptr && !b.is_virtual && b.offset > 0)
            {
                vt.secondary_vptr_offsets.push_back(b.offset);
            }
        }
        for (auto& [vb, off] : def->virtual_base_offsets)
        {
            vt.vbase_offsets.emplace_back(vb, static_cast<std::int64_t>(off));
        }
        std::vector<std::pair<TypeId, std::uint64_t>> base_chain;
        auto                                          collect_bases =
            [&](auto&& self, TypeId cur, std::uint64_t acc) -> void
        {
            auto* r = types_.record(cur);
            if (!r)
            {
                return;
            }
            for (auto& b : r->bases)
            {
                if (b.is_virtual)
                {
                    continue;
                }
                self(self, b.type, acc + b.offset);
            }
            base_chain.emplace_back(cur, acc);
        };
        collect_bases(collect_bases, record, 0);
        for (auto& [vb, off] : def->virtual_base_offsets)
        {
            base_chain.emplace_back(vb, off);
        }
        auto own_it        = record_methods_.find(entity);
        auto find_override = [&](Method const& base_m) -> Method const*
        {
            if (own_it == record_methods_.end())
            {
                return nullptr;
            }
            for (auto& cand : own_it->second)
            {
                if (cand.name == base_m.name && cand.cv == base_m.cv
                    && cand.ref == base_m.ref
                    && types_.get(cand.declaration.type).parameters
                           == types_.get(base_m.declaration.type).parameters)
                {
                    return &cand;
                }
            }
            return nullptr;
        };
        std::set<std::pair<std::string, std::vector<TypeId>>> seen_slots;
        for (auto [owner, base_off] : base_chain)
        {
            auto mit = record_methods_.find(types_.get(owner).entity);
            if (mit == record_methods_.end())
            {
                continue;
            }
            for (auto& m : mit->second)
            {
                if (m.dispatch == vm::invalid)
                {
                    continue;
                }
                auto key = std::pair{
                    m.name,
                    types_.get(m.declaration.type).parameters
                };
                Method const* ov = owner == record ? &m : find_override(m);
                bool          is_new_slot = seen_slots.insert(key).second;
                if (!is_new_slot && base_off == 0)
                {
                    continue;
                }
                VTableSlot slot;
                slot.name              = m.name;
                slot.declaring_record  = owner;
                slot.overriding_record = ov ? record : owner;
                slot.slot_index        = std::uint32_t(vt.slots.size());
                slot.function_id       = ov ? ov->function : m.function;
                slot.pure              = ov ? ov->pure : m.pure;
                slot.deleted           = ov ? ov->deleted : m.deleted;
                if (ov && owner != record && base_off > 0)
                {
                    slot.this_adjustment = -static_cast<std::int64_t>(base_off);
                    slot.needs_thunk     = true;
                    slot.thunk_symbol    = light::npabi::ThunkSymbol(
                        'n',
                        slot.this_adjustment,
                        rname + "_" + m.name
                    );
                }
                vt.slots.push_back(std::move(slot));
            }
        }
        return vt;
    }

    RttiDescriptor Session::compute_rtti_descriptor(TypeId record) const
    {
        auto* def = types_.record(record);
        if (!def)
        {
            fail(Error::Type, "RTTI descriptor requires complete record type");
        }
        auto        entity = types_.get(record).entity;
        std::string rname  = reflection_identifier({ReflectKind::Type, record});
        if (rname.empty())
        {
            rname = "R" + std::to_string(entity.slot);
        }
        RttiDescriptor rtti;
        rtti.record          = record;
        rtti.mangled_name    = rname;
        rtti.typeinfo_symbol = "_NR" + rname;
        rtti.type_hash       = light::npabi::TypeHash(rtti.mangled_name);
        if (final_records_.contains(entity))
        {
            rtti.flags |= light::npabi::tiflags::IsFinal;
        }
        if (def->traits.polymorphic)
        {
            rtti.flags |= light::npabi::tiflags::IsPolymorphic;
        }
        if (!def->virtual_bases.empty())
        {
            rtti.flags |= light::npabi::tiflags::HasVirtualBases;
        }
        for (auto& b : def->bases)
        {
            rtti.bases.push_back(
                {b.type, b.offset, b.is_virtual, b.access == Access::Public}
            );
        }
        if (rtti.bases.size() == 1 && !rtti.bases[0].is_virtual
            && rtti.bases[0].is_public && rtti.bases[0].offset == 0)
        {
            rtti.is_si_class = true;
        }
        else if (!rtti.bases.empty())
        {
            rtti.is_vmi_class = true;
        }
        return rtti;
    }

    std::array<std::uint8_t, 16> Session::abi_record_fingerprint(
        TypeId record
    ) const
    {
        auto* def = types_.record(record);
        if (!def)
        {
            fail(Error::Type, "ABI fingerprint requires complete record type");
        }
        auto        vt   = compute_vtable_layout(record);
        auto        rtti = compute_rtti_descriptor(record);
        std::string sig  = "npabi;sz=" + std::to_string(def->layout.size)
                           + ";al=" + std::to_string(def->layout.alignment)
                           + ";nv=" + std::to_string(def->nvsize)
                           + ";vp=" + std::to_string(def->has_vptr)
                           + ";emp=" + std::to_string(def->empty_class);
        for (auto& b : def->bases)
        {
            sig += ";b:" + std::to_string(b.offset) + ","
                   + std::to_string(b.is_virtual) + ","
                   + std::to_string(unsigned(b.access));
        }
        for (auto& m : def->members)
        {
            sig += ";m:" + m.name + "@" + std::to_string(m.offset) + ","
                   + std::to_string(m.no_unique_address);
        }
        for (auto& [vb, off] : vt.vbase_offsets)
        {
            sig += ";vb:" + std::to_string(off);
        }
        for (auto& s : vt.slots)
        {
            sig += ";vs:" + s.name + "," + std::to_string(s.slot_index) + ","
                   + std::to_string(s.this_adjustment) + ","
                   + std::to_string(s.needs_thunk);
        }
        sig += ";rtti:" + rtti.mangled_name + "," + std::to_string(rtti.flags);
        return npabi_hash::blake3_128(sig);
    }

    AbiCompatibilityReport Session::check_cross_module_abi(
        Session const& a,
        TypeId         ra,
        Session const& b,
        TypeId         rb
    )
    {
        AbiCompatibilityReport rep;
        auto*                  da = a.types_.record(ra);
        auto*                  db = b.types_.record(rb);
        if (!da || !db)
        {
            rep.compatible = false;
            rep.mismatches.push_back("incomplete record type");
            return rep;
        }
        rep.lhs_fingerprint = a.abi_record_fingerprint(ra);
        rep.rhs_fingerprint = b.abi_record_fingerprint(rb);
        if (da->layout.size != db->layout.size)
        {
            rep.mismatches.push_back(
                "size mismatch: " + std::to_string(da->layout.size) + " vs "
                + std::to_string(db->layout.size)
            );
        }
        if (da->layout.alignment != db->layout.alignment)
        {
            rep.mismatches.push_back(
                "alignment mismatch: " + std::to_string(da->layout.alignment)
                + " vs " + std::to_string(db->layout.alignment)
            );
        }
        if (da->has_vptr != db->has_vptr)
        {
            rep.mismatches.push_back("vptr presence mismatch");
        }
        if (da->members.size() != db->members.size())
        {
            rep.mismatches.push_back("member count mismatch");
        }
        else
        {
            for (std::size_t i = 0; i < da->members.size(); ++i)
            {
                if (da->members[i].offset != db->members[i].offset)
                {
                    rep.mismatches.push_back(
                        "member '" + da->members[i].name + "' offset mismatch"
                    );
                }
            }
        }
        auto vta = a.compute_vtable_layout(ra),
             vtb = b.compute_vtable_layout(rb);
        if (vta.slots.size() != vtb.slots.size())
        {
            rep.mismatches.push_back("vtable slot count mismatch");
        }
        else
        {
            for (std::size_t i = 0; i < vta.slots.size(); ++i)
            {
                if (vta.slots[i].name != vtb.slots[i].name
                    || vta.slots[i].this_adjustment
                           != vtb.slots[i].this_adjustment)
                {
                    rep.mismatches.push_back(
                        "vtable slot " + std::to_string(i) + " mismatch"
                    );
                }
            }
        }
        if (vta.vbase_offsets.size() != vtb.vbase_offsets.size())
        {
            rep.mismatches.push_back("virtual base count mismatch");
        }
        if (rep.lhs_fingerprint != rep.rhs_fingerprint
            && rep.mismatches.empty())
        {
            rep.mismatches.push_back("NPABI fingerprint mismatch");
        }
        rep.compatible = rep.mismatches.empty()
                         && rep.lhs_fingerprint == rep.rhs_fingerprint;
        return rep;
    }

    std::vector<Session::AbiVirtual> Session::abi_virtual_methods(
        TypeId record
    ) const
    {
        std::vector<AbiVirtual> out;
        auto it = record_methods_.find(types_.get(record).entity);
        if (it == record_methods_.end())
        {
            return out;
        }
        for (auto& m : it->second)
        {
            if (m.dispatch != vm::invalid)
            {
                out.push_back(
                    {m.name,
                     m.declaration.type,
                     m.cv,
                     m.ref,
                     m.pure,
                     m.deleted,
                     m.final_,
                     m.function,
                     m.dispatch}
                );
            }
        }
        return out;
    }

    Progress Session::advance(FileId file, pg::StreamingParser& parser)
    {
        if (sealed_ || failed_)
        {
            return {Status::Conflict};
        }
        try
        {
            if (stop_.stop_requested())
            {
                fail(Error::Cancelled, "semantic session cancelled");
            }
            if (graph_->poisoned() || parser.failed() || parser.rejected())
            {
                fatal();
                return {Status::Invalid};
            }
            auto root = parser.root();
            if (graph_->syntax_root(file) != root)
            {
                fail(Error::Conflict, "foreign or unregistered parser root");
            }
            auto it = files_.find(file);
            if (it == files_.end())
            {
                auto scope = scopes_.create(file);
                (void)scopes_.declare(
                    scope,
                    {"__builtin_va_list",
                     NameKind::Type,
                     types_.pointer(types_.builtin(Builtin::Char)),
                     root,
                     file,
                     0}
                );
                it = files_.emplace(file, FileState{root, scope, scope}).first;
            }
            else if (!it->second.root)
            {
                it->second.root = root;
                if (scopes_.existing(it->second.scope, "__builtin_va_list")
                        .empty())
                {
                    (void)scopes_.declare(
                        it->second.scope,
                        {"__builtin_va_list",
                         NameKind::Type,
                         types_.pointer(types_.builtin(Builtin::Char)),
                         root,
                         file,
                         0}
                    );
                }
            }
            auto& state = it->second;
            if (state.blocked)
            {
                return {state.block_status};
            }
            if (state.closed)
            {
                return {Status::Valid};
            }
            std::size_t n = 0;
            while (auto a = region(state))
            {
                if (stats_.regions >= opt_.max_regions)
                {
                    fail(Error::Budget, "semantic region budget");
                }
                if (!graph_->info(*a).syntax_closed)
                {
                    auto acc = graph_->try_read({*a, pg::SyntaxAccepted});
                    if (!acc || !acc->final())
                    {
                        break;
                    }
                    if (state.tried_anchor == *a)
                    {
                        break;
                    }
                    try
                    {
                        if (!resolve_known(parser, state, *a))
                        {
                            state.tried_anchor = *a;
                            break;
                        }
                    }
                    catch (Failure const& e)
                    {
                        auto rgn =
                            graph_->try_read({*a, st::Field(st::Facet::Range)});
                        auto sp = rgn && rgn->final()
                                          && rgn->value.get<st::SourceSpan>()
                                      ? *rgn->value.get<st::SourceSpan>()
                                      : st::SourceSpan{file, {}};
                        issue(sp, e);
                        state.blocked      = true;
                        state.block_status = status(e.code());
                        return {status(e.code()), n};
                    }
                    catch (std::exception const& e)
                    {
                        auto rgn =
                            graph_->try_read({*a, st::Field(st::Facet::Range)});
                        auto    sp = rgn && rgn->final()
                                             && rgn->value.get<st::SourceSpan>()
                                         ? *rgn->value.get<st::SourceSpan>()
                                         : st::SourceSpan{file, {}};
                        Failure wrapped(
                            Error::Conflict,
                            e.what(),
                            static_cast<std::uint32_t>(
                                diagnostics::ErrorCode::
                                    InternalUnexpectedException
                            )
                        );
                        issue(sp, wrapped);
                        state.blocked      = true;
                        state.block_status = Status::Conflict;
                        return {Status::Conflict, n};
                    }
                    state.tried_anchor = {};
                }
                auto edge =
                    graph_->read({*a, st::Child(ast::Role::Alternative)});
                auto selected = edge.value.get<NodeId>();
                if (!edge.final() || !selected)
                {
                    break;
                }
                Tree tree(*graph_, file, opt_.max_region_nodes);
                try
                {
                    if (auto enter_f =
                            graph_->try_read({*a, pg::NamespaceEnter});
                        enter_f && enter_f->final()
                        && enter_f->value.get<std::uint64_t>())
                    {
                        std::uint64_t flags =
                            *enter_f->value.get<std::uint64_t>();
                        state.scope_stack.push_back(
                            {state.scope,
                             state.active_linkage,
                             state.active_exported, state.active_consteval}
                        );
                        state.active_consteval |= (flags & pg::ScopeFlagConsteval) != 0;
                        bool is_export = (flags & pg::ScopeFlagExport) != 0;
                        if (is_export)
                        {
                            state.active_exported = true;
                        }
                        if (flags & pg::ScopeFlagExternC)
                        {
                            state.active_linkage = LinkageSpec::C;
                        }
                        else if (flags & pg::ScopeFlagExternCpp)
                        {
                            state.active_linkage = LinkageSpec::Cpp;
                        }
                        if (flags & pg::ScopeFlagNamespace)
                        {
                            auto r_end = tree.get(*selected).span.range.end();
                            bool at_file_scope =
                                (state.scope == state.file_scope);
                            if (flags & pg::ScopeFlagUnnamed)
                            {
                                if (is_export)
                                {
                                    fail(
                                        Error::Type,
                                        "cannot export unnamed namespace"
                                    );
                                }
                                auto ui = unnamed_namespaces_.find(state.scope);
                                if (ui == unnamed_namespaces_.end())
                                {
                                    auto ns = scopes_.create(file, state.scope);
                                    namespace_scopes_.insert(ns);
                                    scopes_.using_namespace(
                                        state.scope,
                                        ns,
                                        r_end
                                    );
                                    ui = unnamed_namespaces_
                                             .emplace(state.scope, ns)
                                             .first;
                                }
                                state.scope = ui->second;
                            }
                            else
                            {
                                auto        name_toks = tree.kids(*selected);
                                ScopeId     parent_at_entry = state.scope;
                                std::string first_ns_name;
                                for (std::size_t ni = 0; ni < name_toks.size();
                                     ++ni)
                                {
                                    if (ni == 0)
                                    {
                                        first_ns_name =
                                            tree.identifier(name_toks[ni]);
                                    }
                                    state.scope = open_namespace(
                                        tree,
                                        name_toks[ni],
                                        state.scope,
                                        *selected
                                    );
                                }
                                if (state.active_exported && at_file_scope
                                    && !first_ns_name.empty())
                                {
                                    for (auto sym : scopes_.existing(
                                             parent_at_entry,
                                             first_ns_name
                                         ))
                                    {
                                        auto& decl = scopes_.get(sym);
                                        if (decl.file == file
                                            && decl.kind == NameKind::Namespace)
                                        {
                                            state.module.exports.insert(sym);
                                        }
                                    }
                                }
                            }
                            scopes_.advance_chain(state.scope, r_end);
                        }
                        publish(
                            *a,
                            SemanticStatus,
                            st::Value::u64(unsigned(Status::Valid))
                        );
                    }
                    else if (
                        auto exit_f = graph_->try_read({*a, pg::NamespaceExit});
                        exit_f && exit_f->final() && exit_f->value.get<bool>()
                        && *exit_f->value.get<bool>()
                    )
                    {
                        auto r_end = tree.get(*selected).span.range.end();
                        scopes_.advance_chain(state.scope, r_end);
                        if (!state.scope_stack.empty())
                        {
                            auto frame = state.scope_stack.back();
                            state.scope_stack.pop_back();
                            state.scope           = frame.prev_scope;
                            state.active_linkage  = frame.prev_linkage;
                            state.active_exported = frame.prev_exported;
                            state.active_consteval = frame.prev_consteval;
                        }
                        scopes_.advance_chain(state.scope, r_end);
                        publish(
                            *a,
                            SemanticStatus,
                            st::Value::u64(unsigned(Status::Valid))
                        );
                    }
                    else
                    {
                        auto r_end = tree.get(*selected).span.range.end();
                        // A reopened namespace still has declarations inside this
                        // region. Advancing it past those declarations is premature.
                        auto region = *selected;
                        // Look through transparent wrappers only. Module fragments
                        // and attributed declarations may have several children.
                        while (!namespace_scopes_.empty())
                        {
                            auto symbol = tree.get(region).symbol;
                            if (symbol == "namespace-definition" || symbol == "export-declaration") break;
                            auto children = tree.kids(region);
                            if (children.size() != 1) break;
                            region = children.front();
                        }
                        auto kind = tree.get(region).symbol;
                        for (auto ns : namespace_scopes_)
                        {
                            if (kind == "namespace-definition" || kind == "export-declaration"
                                || scopes_.file_of(ns) != file || ns == state.scope)
                            {
                                continue;
                            }
                            bool is_anc = false;
                            for (auto p = state.scope; p; p = scopes_.parent(p))
                            {
                                if (p == ns)
                                {
                                    is_anc = true;
                                    break;
                                }
                            }
                            if (!is_anc)
                            {
                                scopes_.advance_if_open(ns, r_end);
                            }
                        }
                        if (auto cached = graph_->try_read({*a, pg::AliasPayload}))
                        {
                            auto data = cached->value.get<std::uint64_t>();
                            if (!data || state.scope == state.file_scope
                                || !namespace_scopes_.contains(state.scope)
                                || ((*data & 255) >> 2) >= unsigned(Builtin::Count))
                                fail(Error::InvalidBytecode, "invalid namespace alias payload");
                            auto token = tree.kids(*selected).at(0);
                            auto type = types_.builtin(Builtin((*data & 255) >> 2));
                            if (auto cv = CV(*data & 3); cv != CV::None)
                                type = types_.qualify(type, cv);
                            auto alias = scopes_.declare(state.scope,
                                {tree.identifier(token), NameKind::Type, type,
                                 *selected, file, *data >> 8});
                            type_alias_symbols_.insert(alias);
                            publish_type(*selected, type);
                        }
                        else if (state.active_exported
                            && state.scope == state.file_scope
                            && state.active_linkage == LinkageSpec::None)
                        {
                            export_functions(tree, *selected, state.scope);
                        }
                        else if (
                            state.active_exported
                            && state.scope == state.file_scope
                        )
                        {
                            auto before = scopes_.declarations(state.scope);
                            std::set<SymbolId> before_set(
                                before.begin(),
                                before.end()
                            );
                            analyze_declaration(
                                tree,
                                *selected,
                                state.scope,
                                nullptr,
                                state.active_linkage
                            );
                            for (auto sym : scopes_.declarations(state.scope))
                            {
                                if (before_set.contains(sym))
                                {
                                    continue;
                                }
                                if (scopes_.get(sym).file == file)
                                {
                                    state.module.exports.insert(sym);
                                }
                            }
                        }
                        else
                        {
                            analyze_declaration(
                                tree,
                                *selected,
                                state.scope,
                                nullptr,
                                state.active_linkage
                            );
                        }
                        // Only cache closed, context-free spellings. Even
                        // when an identifier currently resolves to a builtin,
                        // it must be looked up again in the importing scope.
                        if (parser.recording_derivations() && kind == "alias-declaration"
                            && namespace_scopes_.contains(state.scope))
                        {
                            auto kids = tree.kids(region);
                            auto rhs = tree.direct(region, "defining-type-id");
                            if (rhs && kids.size() == 5 && tree.get(kids[1]).token == Token::Identifier)
                            {
                                auto primitive = [&](NodeId id) {
                                    switch (tree.get(id).token)
                                    {
                                        case Token::KwUnsigned: case Token::KwSigned:
                                        case Token::KwChar: case Token::KwShort:
                                        case Token::KwInt: case Token::KwLong:
                                        case Token::KwBool: case Token::KwFloat:
                                        case Token::KwDouble: case Token::KwVoid:
                                        case Token::KwConst: case Token::KwVolatile:
                                            return true;
                                        default: return false;
                                    }
                                };
                                auto symbols = scopes_.existing(state.scope, tree.identifier(kids[1]));
                                if (symbols.size() == 1 && type_alias_symbols_.contains(symbols[0])
                                    && std::ranges::all_of(tree.tokens(rhs, opt_.max_region_nodes), primitive))
                                {
                                    auto const& decl = scopes_.get(symbols[0]);
                                    auto const& type = types_.get(decl.type);
                                    if (decl.syntax == region && type.kind == TypeKind::Builtin)
                                        parser.record_alias(*a, tree.get(region).span.range,
                                            tree.get(kids[1]).span.range, decl.point,
                                            std::uint8_t(unsigned(type.builtin) * 4 + unsigned(type.cv)));
                                }
                            }
                        }
                        publish(
                            *a,
                            SemanticStatus,
                            st::Value::u64(unsigned(Status::Valid))
                        );
                        scopes_.advance_chain(state.scope, r_end);
                    }
                }
                catch (Failure const& e)
                {
                    auto span = tree.get(*selected).span;
                    issue(span, e);
                    state.blocked      = true;
                    state.block_status = status(e.code());
                    publish(
                        *a,
                        SemanticStatus,
                        st::Value::u64(unsigned(status(e.code())))
                    );
                    return {status(e.code()), n};
                }
                catch (std::exception const& e)
                {
                    auto    span = tree.get(*selected).span;
                    Failure wrapped(
                        Error::Conflict,
                        e.what(),
                        static_cast<std::uint32_t>(
                            diagnostics::ErrorCode::InternalUnexpectedException
                        )
                    );
                    issue(span, wrapped);
                    state.blocked      = true;
                    state.block_status = Status::Conflict;
                    publish(
                        *a,
                        SemanticStatus,
                        st::Value::u64(unsigned(Status::Conflict))
                    );
                    return {Status::Conflict, n};
                }
                ++state.next;
                ++n;
                ++stats_.regions;
            }
            if (parser.complete() && !region(state))
            {
                for (auto ns : namespace_scopes_)
                {
                    if (scopes_.file_of(ns) == file)
                    {
                        scopes_.close(ns);
                    }
                }
                scopes_.close(state.file_scope);
                state.closed = true;
                return {Status::Valid, n};
            }
            return {Status::Pending, n};
        }
        catch (...)
        {
            fatal();
            throw;
        }
    }

    Status Session::finalize()
    {
        if (sealed_)
        {
            return Status::Valid;
        }
        if (failed_ || graph_->poisoned())
        {
            return Status::Conflict;
        }
        if (!issues_.empty())
        {
            return issues_.front().status;
        }
        if (files_.empty() || files_.size() != graph_->stats().files)
        {
            return Status::Pending;
        }
        if (files_.size() != 1)
        {
            // Connected modules and independent translation units.
            std::set<FileId>                              providers;
            std::set<std::pair<std::string, std::string>> modules;
            for (auto& [id, f] : files_)
            {
                if (!f.closed || f.blocked)
                {
                    return Status::Pending;
                }
                if (f.module.is_named_module()
                    && !modules.emplace(f.module.name, f.module.partition)
                            .second)
                {
                    return Status::Unsupported;
                }
                for (auto dep : f.module.imports)
                {
                    providers.insert(dep);
                }
            }
            for (auto& [id, f] : files_)
            {
                if (providers.contains(id) && !f.module.interface_unit
                    && f.module.partition.empty())
                {
                    return Status::Unsupported;
                }
                if (f.module.interface_unit && !f.module.partition.empty())
                {
                    // Every interface partition must be transitively
                    // re-exported from its own primary interface. Check graph
                    // identity, not names.
                    FileState const* primary = nullptr;
                    for (auto& [_, u] : files_)
                    {
                        if (u.module.interface_unit
                            && u.module.name == f.module.name
                            && u.module.partition.empty())
                        {
                            primary = &u;
                        }
                    }
                    if (!primary)
                    {
                        return Status::Unsupported;
                    }
                    std::set<FileId>    visited;
                    std::vector<FileId> todo(
                        primary->module.reexports.begin(),
                        primary->module.reexports.end()
                    );
                    while (!todo.empty())
                    {
                        auto dep = todo.back();
                        todo.pop_back();
                        if (!visited.insert(dep).second)
                        {
                            continue;
                        }
                        auto& u = files_.at(dep);
                        if (u.module.name == f.module.name)
                        {
                            todo.insert(
                                todo.end(),
                                u.module.reexports.begin(),
                                u.module.reexports.end()
                            );
                        }
                    }
                    if (!visited.contains(id))
                    {
                        return Status::Unsupported;
                    }
                }
                if (f.module.private_fragment)
                {
                    for (auto& [other, u] : files_)
                    {
                        if (other != id && u.module.is_named_module()
                            && u.module.name == f.module.name)
                        {
                            return Status::Unsupported;
                        }
                    }
                }
            }
        }
        for (auto& [_, f] : files_)
        {
            if (!f.closed || f.blocked)
            {
                return Status::Pending;
            }
        }
        if (templates_.poisoned() || templates_.has_required_failures())
        {
            return Status::Invalid;
        }
        if (templates_.stats().live_slots || !building_instances_.empty()
            || !building_variable_specializations_.empty())
        {
            return Status::Pending;
        }
        if (virtual_dispatch_dirty_)
        {
            build_dispatch_thunks(functions_);
            virtual_dispatch_dirty_ = false;
        }
        if (!graph_->finish_semantics_and_seal(files_.size()))
        {
            return Status::Pending;
        }
        sealed_ = true;
        return Status::Valid;
    }
}  // namespace light::sema
