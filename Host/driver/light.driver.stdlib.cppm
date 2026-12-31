export module light.driver.stdlib;
import std;
import light.driver.config;
import light.driver.files;

export namespace light::driver::detail
{
    void select_stdlib_imports(
        std::unordered_map<std::string, std::string> const& mod_files,
        std::unordered_map<std::string, ModuleDepInfo> const&
                                          cached_stdlib_deps,
        std::span<std::string_view const> sources,
        ModuleDepInfo&                    dep,
        std::string&                      text,
        std::unordered_map<std::string, std::string_view> const& embedded = {}
    )
    {
        struct ExportIndex
        {
            std::unordered_map<std::string, std::unordered_set<std::string>>
                                                                      by_mod;
            std::unordered_map<std::string, std::vector<std::string>> deps;
        };

        auto is_kw = [](std::string_view w) noexcept
        {
            static constexpr std::string_view kws[] = {
                "alignas",       "alignof",   "auto",      "bool",
                "char",          "char16_t",  "char32_t",  "char8_t",
                "class",         "co_await",  "co_return", "co_yield",
                "concept",       "const",     "consteval", "constexpr",
                "constinit",     "decltype",  "default",   "delete",
                "double",        "enum",      "explicit",  "export",
                "extern",        "false",     "final",     "float",
                "friend",        "inline",    "int",       "long",
                "mutable",       "namespace", "noexcept",  "nullptr",
                "operator",      "override",  "private",   "protected",
                "public",        "register",  "requires",  "return",
                "short",         "signed",    "sizeof",    "static",
                "static_assert", "struct",    "template",  "this",
                "thread_local",  "true",      "typedef",   "typename",
                "union",         "unsigned",  "using",     "virtual",
                "void",          "volatile",  "wchar_t"
            };
            for (auto kw : kws)
            {
                if (kw == w)
                {
                    return true;
                }
            }
            return false;
        };
        auto is_adl_generic = [](std::string_view w) noexcept
        {
            return w == "begin" || w == "end" || w == "cbegin" || w == "cend"
                   || w == "rbegin" || w == "rend" || w == "crbegin"
                   || w == "crend" || w == "swap" || w == "size" || w == "ssize"
                   || w == "empty" || w == "data" || w == "get" || w == "erase"
                   || w == "erase_if" || w == "make_error_code"
                   || w
                          == "make_error_"
                             "condition";
        };

        struct Tok
        {
            bool             is_id = false;
            std::string_view val;
        };

        auto lex_lite = [](std::string_view  s,
                           std::vector<Tok>& toks,
                           bool*             has_str_udl    = nullptr,
                           bool*             has_chrono_udl = nullptr,
                           bool*             has_math_udl   = nullptr)
        {
            auto is_a = [](char c) noexcept
            {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                       || c == '_';
            };
            auto is_an = [&](char c) noexcept
            {
                return is_a(c) || (c >= '0' && c <= '9');
            };
            std::size_t       i = 0;
            std::size_t const n = s.size();
            while (i < n)
            {
                char c = s[i];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                {
                    ++i;
                    continue;
                }
                if (i + 1 < n && c == '/' && s[i + 1] == '/')
                {
                    auto j = s.find('\n', i + 2);
                    i      = (j == std::string_view::npos) ? n : j + 1;
                    continue;
                }
                if (i + 1 < n && c == '/' && s[i + 1] == '*')
                {
                    auto j = s.find("*/", i + 2);
                    i      = (j == std::string_view::npos) ? n : j + 2;
                    continue;
                }
                if (c == 'R' && i + 1 < n && s[i + 1] == '"')
                {
                    auto lp = s.find('(', i + 2);
                    if (lp != std::string_view::npos)
                    {
                        std::string term = ")";
                        term.append(s.substr(i + 2, lp - (i + 2)));
                        term.push_back('"');
                        auto ed = s.find(term, lp + 1);
                        i = (ed == std::string_view::npos) ? n
                                                           : ed + term.size();
                        if (i < n && is_a(s[i]))
                        {
                            std::size_t sj = i;
                            while (sj < n && is_an(s[sj]))
                            {
                                ++sj;
                            }
                            auto suf = s.substr(i, sj - i);
                            if (has_str_udl && (suf == "s" || suf == "sv"))
                            {
                                *has_str_udl = true;
                            }
                            i = sj;
                        }
                        continue;
                    }
                }
                if (c == '"' || c == '\'')
                {
                    auto start = i;
                    char qch = c;
                    ++i;
                    while (i < n)
                    {
                        if (s[i] == '\\')
                        {
                            i += 2;
                            continue;
                        }
                        if (s[i] == qch)
                        {
                            ++i;
                            break;
                        }
                        ++i;
                    }
                    if (has_str_udl)
                        toks.push_back({false, s.substr(start, i - start)});
                    if (qch == '"' && i < n && is_a(s[i]))
                    {
                        std::size_t sj = i;
                        while (sj < n && is_an(s[sj]))
                        {
                            ++sj;
                        }
                        auto suf = s.substr(i, sj - i);
                        if (has_str_udl && (suf == "s" || suf == "sv"))
                        {
                            *has_str_udl = true;
                        }
                        i = sj;
                    }
                    continue;
                }
                if (c >= '0' && c <= '9')
                {
                    std::size_t j = i + 1;
                    while (j < n
                           && (is_an(s[j]) || s[j] == '.' || s[j] == '\''))
                    {
                        ++j;
                    }
                    auto num = s.substr(i, j - i);
                    bool is_hex =
                        num.starts_with("0x") || num.starts_with("0X");
                    std::size_t k = num.size();
                    while (k > 0 && is_a(num[k - 1])
                           && (!is_hex
                               || !(
                                   (num[k - 1] >= 'a' && num[k - 1] <= 'f')
                                   || (num[k - 1] >= 'A' && num[k - 1] <= 'F')
                               )))
                    {
                        --k;
                    }
                    auto suf = num.substr(k);
                    if (has_chrono_udl
                        && (suf == "h" || suf == "min" || suf == "s"
                            || suf == "ms" || suf == "us" || suf == "ns"
                            || suf == "d" || suf == "y"))
                    {
                        *has_chrono_udl = true;
                    }
                    if (has_math_udl
                        && (suf == "i" || suf == "if" || suf == "il"))
                    {
                        *has_math_udl = true;
                    }
                    i = j;
                    continue;
                }
                if (is_a(c))
                {
                    std::size_t j = i + 1;
                    while (j < n && is_an(s[j]))
                    {
                        ++j;
                    }
                    toks.push_back({true, s.substr(i, j - i)});
                    i = j;
                    continue;
                }
                if (i + 1 < n && c == '-' && s[i + 1] == '>')
                {
                    toks.push_back({false, s.substr(i, 2)});
                    i += 2;
                    continue;
                }
                if (i + 1 < n && c == ':' && s[i + 1] == ':')
                {
                    toks.push_back({false, s.substr(i, 2)});
                    i += 2;
                    continue;
                }
                toks.push_back({false, s.substr(i, 1)});
                ++i;
            }
        };

        ExportIndex exp_idx;
        {
            std::vector<Tok> toks;
            for (auto const& sub_m : dep.exported_imports)
            {
                std::string disk_text;
                std::string_view sub_txt;
                if (auto unit = embedded.find(sub_m); unit != embedded.end())
                {
                    sub_txt = unit->second;
                    exp_idx.deps[sub_m] = scan_module_deps(sub_m, sub_txt).imports;
                }
                else
                {
                    auto mit = mod_files.find(sub_m);
                    if (mit == mod_files.end() || !detail::read_file_text(mit->second, disk_text))
                        continue;
                    sub_txt = disk_text;
                    auto cdit = cached_stdlib_deps.find(mit->second);
                    exp_idx.deps[sub_m] = cdit != cached_stdlib_deps.end()
                        ? cdit->second.imports : scan_module_deps(mit->second, sub_txt).imports;
                }
                toks.clear();
                lex_lite(sub_txt, toks);
                auto&             out_set = exp_idx.by_mod[sub_m];
                int               brace = 0, paren = 0, bracket = 0, tangle = 0;
                bool              await_tangle      = false;
                bool              pending_export_ns = false;
                bool              pending_nested_ns = false;
                bool              in_using          = false;
                bool              after_rhs         = false;
                bool              pending_enum      = false;
                bool              enum_scoped       = false;
                int               unscoped_enum_d   = -1;
                std::vector<int>  ns_stack;
                std::size_t const m = toks.size();
                for (std::size_t ti = 0; ti < m; ++ti)
                {
                    Tok const  cur = toks[ti];
                    Tok const  nxt = (ti + 1 < m) ? toks[ti + 1] : Tok{};
                    Tok const  prv = (ti > 0) ? toks[ti - 1] : Tok{};
                    bool const in_exp_ns =
                        !ns_stack.empty() && brace == ns_stack.back();
                    if (cur.is_id && cur.val == "export" && brace == 0
                        && nxt.is_id && nxt.val == "namespace")
                    {
                        pending_export_ns = true;
                        continue;
                    }
                    if (in_exp_ns && cur.is_id && cur.val == "namespace"
                        && !(prv.is_id && prv.val == "using"))
                    {
                        pending_nested_ns = true;
                        continue;
                    }
                    if (pending_export_ns || pending_nested_ns)
                    {
                        if (cur.is_id && !is_kw(cur.val) && cur.val != "std"
                            && cur.val != "luna")
                        {
                            out_set.emplace(cur.val);
                        }
                        else if (!cur.is_id && cur.val == "{")
                        {
                            ++brace;
                            ns_stack.push_back(brace);
                            pending_export_ns = false;
                            pending_nested_ns = false;
                        }
                        else if (!cur.is_id && cur.val == ";")
                        {
                            pending_export_ns = false;
                            pending_nested_ns = false;
                        }
                        continue;
                    }
                    if (unscoped_enum_d == brace && brace > 0)
                    {
                        if (cur.is_id && !after_rhs && !is_kw(cur.val))
                        {
                            out_set.emplace(cur.val);
                        }
                        else if (!cur.is_id && cur.val == "=")
                        {
                            after_rhs = true;
                        }
                        else if (!cur.is_id && cur.val == ",")
                        {
                            after_rhs = false;
                        }
                        else if (!cur.is_id && cur.val == "}")
                        {
                            unscoped_enum_d = -1;
                            after_rhs       = false;
                            --brace;
                        }
                        continue;
                    }
                    if (in_exp_ns && paren == 0 && bracket == 0 && tangle == 0)
                    {
                        if (cur.is_id && cur.val == "template")
                        {
                            await_tangle = true;
                            continue;
                        }
                        if (await_tangle && !cur.is_id && cur.val == "<")
                        {
                            tangle       = 1;
                            await_tangle = false;
                            continue;
                        }
                        if (cur.is_id && cur.val == "using"
                            && !(
                                nxt.is_id
                                && nxt.val
                                       == "name"
                                          "spac"
                                          "e"
                            ))
                        {
                            in_using  = true;
                            after_rhs = false;
                            continue;
                        }
                        if (cur.is_id && cur.val == "enum")
                        {
                            pending_enum = true;
                            enum_scoped  = false;
                            continue;
                        }
                        if (pending_enum)
                        {
                            if (cur.is_id
                                && (cur.val
                                        == "cla"
                                           "ss"
                                    || cur.val == "struct"))
                            {
                                enum_scoped = true;
                                continue;
                            }
                            if (cur.is_id && !is_kw(cur.val))
                            {
                                out_set.emplace(cur.val);
                                continue;
                            }
                            if (!cur.is_id && cur.val == "{")
                            {
                                ++brace;
                                if (!enum_scoped)
                                {
                                    unscoped_enum_d = brace;
                                }
                                pending_enum = false;
                                after_rhs    = false;
                                continue;
                            }
                            if (!cur.is_id && cur.val == ";")
                            {
                                pending_enum = false;
                                after_rhs    = false;
                                continue;
                            }
                        }
                        if (!cur.is_id && (cur.val == "=" || cur.val == "->"))
                        {
                            after_rhs = true;
                        }
                        else if (!cur.is_id && cur.val == ";")
                        {
                            after_rhs    = false;
                            in_using     = false;
                            await_tangle = false;
                        }
                        else if (
                            !after_rhs && cur.is_id && !is_kw(cur.val)
                            && !(
                                prv.is_id
                                && prv.val
                                       == "oper"
                                          "ator"
                            )
                        )
                        {
                            if (prv.is_id
                                && (prv.val
                                        == "str"
                                           "uct"
                                    || prv.val == "class" || prv.val == "union"
                                    || prv.val == "concept"))
                            {
                                if (!(!nxt.is_id && nxt.val == "<"))
                                {
                                    out_set.emplace(cur.val);
                                }
                            }
                            else if (
                                in_using && !nxt.is_id
                                && (nxt.val == "=" || nxt.val == ";"
                                    || nxt.val == ",")
                            )
                            {
                                out_set.emplace(cur.val);
                            }
                            else if (
                                !nxt.is_id
                                && (nxt.val == "(" || nxt.val == "="
                                    || nxt.val == ";" || nxt.val == "["
                                    || nxt.val == "{")
                            )
                            {
                                out_set.emplace(cur.val);
                            }
                        }
                    }
                    else if (tangle > 0)
                    {
                        if (!cur.is_id && cur.val == "<")
                        {
                            ++tangle;
                        }
                        else if (!cur.is_id && cur.val == ">")
                        {
                            --tangle;
                        }
                        continue;
                    }
                    if (!cur.is_id)
                    {
                        if (cur.val == "{")
                        {
                            ++brace;
                            after_rhs    = false;
                            in_using     = false;
                            await_tangle = false;
                        }
                        else if (cur.val == "}")
                        {
                            if (!ns_stack.empty() && ns_stack.back() == brace)
                            {
                                ns_stack.pop_back();
                            }
                            if (brace > 0)
                            {
                                --brace;
                            }
                            after_rhs = false;
                        }
                        else if (cur.val == "(")
                        {
                            ++paren;
                            if (in_exp_ns && paren == 1 && !after_rhs
                                && ti + 3 < m && !toks[ti + 1].is_id
                                && toks[ti + 1].val == "*" && toks[ti + 2].is_id
                                && !toks[ti + 3].is_id
                                && toks[ti + 3].val == "(")
                            {
                                out_set.emplace(toks[ti + 2].val);
                            }
                        }
                        else if (cur.val == ")")
                        {
                            if (paren > 0)
                            {
                                --paren;
                            }
                        }
                        else if (cur.val == "[")
                        {
                            ++bracket;
                        }
                        else if (cur.val == "]")
                        {
                            if (bracket > 0)
                            {
                                --bracket;
                            }
                        }
                    }
                }
            }

        }

        std::unordered_set<std::string> user_ids;
        bool simple_print = mod_files.contains("std.print") || embedded.contains("std.print");
        bool uses_print = false;
        bool                            has_str_udl    = false;
        bool                            has_chrono_udl = false;
        bool                            has_math_udl   = false;
        bool                            has_coro       = false;
        bool                            needs_adl_core = false;
        std::vector<Tok>                utoks;
        for (auto source : sources)
        {
            utoks.clear();
            lex_lite(
                source,
                utoks,
                &has_str_udl,
                &has_chrono_udl,
                &has_math_udl
            );
            // An alias or using-directive may expose library names without a
            // std:: prefix. In that case retain the conservative identifier
            // scan.
            bool open_namespace = false;
            bool explicit_pal   = false;
            for (std::size_t i = 1; i < utoks.size(); ++i)
            {
                if (utoks[i].val == "pal" && utoks[i - 1].val == "import")
                {
                    explicit_pal = true;
                }
                if (utoks[i].val == "std"
                    && (utoks[i - 1].val == "namespace"
                        || utoks[i - 1].val == "="))
                {
                    open_namespace = true;
                }
            }

            for (std::size_t ti = 0; ti < utoks.size(); ++ti)
            {
                if (!utoks[ti].is_id)
                {
                    continue;
                }
                auto w = utoks[ti].val;
                if (explicit_pal && (w == "luna" || w == "pal"))
                {
                    continue;
                }
                if (w == "println" || w == "print")
                {
                    uses_print = true;
                    // Keep stream overloads, dynamic widths and custom
                    // formatters on the full library path.
                    if (ti + 2 >= utoks.size() || utoks[ti + 1].val != "(")
                    {
                        simple_print = false;
                    }
                    else
                    {
                        auto fmt = utoks[ti + 2].val;
                        if (!(w == "println" && fmt == ")")
                            && !fmt.starts_with('"'))
                        {
                            simple_print = false;
                        }
                        for (std::size_t i = 0; i < fmt.size(); ++i)
                        {
                            if (fmt[i] != '{' && fmt[i] != '}')
                            {
                                continue;
                            }
                            if (i + 1 < fmt.size() && fmt[i + 1] == fmt[i])
                            {
                                ++i;
                                continue;
                            }
                            auto close = fmt.find('}', i + 1);
                            if (fmt[i] != '{' || close == fmt.npos)
                            {
                                simple_print = false;
                                break;
                            }
                            auto field = fmt.substr(i + 1, close - i - 1);
                            auto colon = field.find(':');
                            auto index = field.substr(0, colon);
                            if (index.find_first_not_of("0123456789")
                                != field.npos)
                            {
                                simple_print = false;
                            }
                            if (colon != field.npos)
                            {
                                auto spec = field.substr(colon + 1);
                                if (spec.size() > 1
                                    && std::string_view("<>^").contains(
                                        spec[1]
                                    ))
                                {
                                    spec.remove_prefix(2);
                                }
                                else if (
                                    !spec.empty()
                                    && std::string_view("<>^").contains(
                                        spec.front()
                                    )
                                )
                                {
                                    spec.remove_prefix(1);
                                }
                                if (spec.starts_with('+'))
                                {
                                    spec.remove_prefix(1);
                                }
                                if (spec.starts_with('#'))
                                {
                                    spec.remove_prefix(1);
                                }
                                auto width =
                                    spec.find_first_not_of("0123456789");
                                if (width != spec.npos)
                                {
                                    spec.remove_prefix(width);
                                    if (spec.starts_with('.'))
                                    {
                                        spec.remove_prefix(1);
                                        while (!spec.empty()
                                               && spec.front() >= '0'
                                               && spec.front() <= '9')
                                        {
                                            spec.remove_prefix(1);
                                        }
                                    }
                                    if (spec.size() > 1
                                        || (!spec.empty()
                                            && !std::string_view("dxXobBsf")
                                                    .contains(spec.front())))
                                    {
                                        simple_print = false;
                                    }
                                }
                            }
                            i = close;
                        }
                    }
                }
                if (w == "co_await" || w == "co_yield" || w == "co_return")
                {
                    has_coro = true;
                }
                if (ti > 0 && !utoks[ti - 1].is_id
                    && (utoks[ti - 1].val == "." || utoks[ti - 1].val == "->"))
                {
                    continue;
                }
                if (!is_kw(w))
                {
                    // A local declaration is not a reference to a library
                    // export. Keep qualified names and unqualified calls
                    // (including ADL).
                    if (open_namespace || w == "luna" || w == "pal"
                        || (ti && utoks[ti - 1].val == "::")
                        || (ti + 1 < utoks.size()
                            && (utoks[ti + 1].val == "("
                                || utoks[ti + 1].val == "<")))
                    {
                        user_ids.emplace(w);
                    }
                    // A local class or variable named "empty"
                    // does not imply a call to std::empty.
                    if (is_adl_generic(w)
                        && ((ti && utoks[ti - 1].val == "::")
                            || (ti + 1 < utoks.size()
                                && (utoks[ti + 1].val == "("
                                    || utoks[ti + 1].val == "<"))))
                    {
                        needs_adl_core = true;
                    }
                }
            }
        }

        // Load the core type aliases unconditionally. Other
        // exports pull in their own dependency closure below.
        // Keep the broader core for calls that can find
        // overloads through argument-dependent lookup.
        std::unordered_set<std::string> needed{"std.types"};
        if (needs_adl_core || user_ids.contains("pal")
            || user_ids.contains("luna"))
        {
            needed.insert(
                {"pal",
                 "std.traits",
                 "std.utility",
                 "std.limits",
                 "std.exception",
                 "std.memory",
                 "std.iterator"}
            );
        }
        if (has_str_udl)
        {
            needed.insert("std.collections.string");
            needed.insert("std.chrono");
        }
        if (has_chrono_udl)
        {
            needed.insert("std.chrono");
        }
        if (has_math_udl)
        {
            needed.insert("std.math");
        }
        if (has_coro)
        {
            needed.insert("std.execution");
        }
        for (auto const& [sub_m, exps] : exp_idx.by_mod)
        {
            if (needed.contains(sub_m))
            {
                continue;
            }
            bool const is_core = needed.contains(sub_m);
            for (auto const& uid : user_ids)
            {
                if (!is_core && is_adl_generic(uid))
                {
                    continue;
                }
                if (simple_print && (uid == "print" || uid == "println")
                    && (sub_m == "std.text" || sub_m == "std.io"))
                    continue;
                if (exps.contains(uid))
                {
                    needed.insert(sub_m);
                    break;
                }
            }
        }
        std::vector<std::string> work_q(needed.begin(), needed.end());
        while (!work_q.empty())
        {
            std::string cur_m = std::move(work_q.back());
            work_q.pop_back();
            if (auto dit = exp_idx.deps.find(cur_m); dit != exp_idx.deps.end())
            {
                for (auto const& dm : dit->second)
                {
                    if (needed.insert(dm).second)
                    {
                        work_q.push_back(dm);
                    }
                }
            }
        }

        std::string              synth;
        std::vector<std::string> kept;
        for (auto const& sub_m : dep.exported_imports)
        {
            if (needed.contains(sub_m))
            {
                synth.append("export import ");
                synth.append(sub_m);
                synth.append(";\n");
                kept.push_back(sub_m);
            }
        }
        if (simple_print && uses_print && !needed.contains("std.text")
            && !needed.contains("std.io"))
        {
            synth.append("export import std.print;\n");
            kept.push_back("std.print");
        }
        if (!kept.empty() && kept.size() < dep.exported_imports.size())
        {
            text                 = std::move(synth);
            dep.imports          = kept;
            dep.exported_imports = std::move(kept);
        }
    }
}  // namespace light::driver::detail
