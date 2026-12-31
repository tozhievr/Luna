// LunaLint reporting (RFC-0001 §15): results, fingerprints, suppressions,
// baseline, canonical ordering, JSON v1 and human text. Localisation is the
// very last step; machine keys and structured arguments never change.
export module lunalint.report;

import std;
import lunalint.json;
import lunalint.core;
import lunalint.text;

export namespace lunalint::report
{
    // ───────────────────────── message catalogue ─────────────────────────
    // Public key = "<rule id>.<local key>". The Diagnostics Broker owns the
    // real language packs; this table is the fallback used by the standalone
    // CLI.

    struct Template
    {
        std::string_view en;
        std::string_view ru;
    };

    [[nodiscard]] inline Template const* find_template(
        std::string_view rule,
        std::string_view key
    )
    {
        static std::map<std::string, Template, std::less<>> const table = {
            {"style.trailing-space.trailing_space",
             {"{count} trailing whitespace character(s) at the end of line "
              "{line}.",
              "В конце строки {line} остаётся горизонтальный пробел (символов: "
              "{count})."}},
            {"style.line-length.line_too_long",
             {"Line {line} is {width} columns wide; the limit is {limit}.",
              "Строка {line} занимает {width} колонок при пределе {limit}."}},
            {"style.brace-line.open_brace_not_first",
             {"The opening brace must be the first significant token on its "
              "line (line {line}).",
              "Открывающая фигурная скобка должна быть первой значимой "
              "лексемой строки (строка {line})."}},
            {"style.brace-line.close_brace_not_first",
             {"The closing brace must be alone before any other significant "
              "token on its line (line {line}).",
              "Закрывающая фигурная скобка должна стоять в строке раньше любых "
              "других значимых лексем (строка {line})."}},
            {"style.uppercase-id.uppercase_in_name",
             {"The {kind} name '{name}' contains the uppercase letter "
              "'{character}'.",
              "Имя ({kind}) '{name}' содержит заглавную букву '{character}'."}},
            {"style.id-length.name_too_long",
             {"The {kind} name '{name}' has {length} characters; the limit is "
              "{limit}.",
              "Имя ({kind}) '{name}' состоит из {length} символов при пределе "
              "{limit}."}},
            {"lint.suppression.unknown_rule",
             {"The suppression names an unknown rule '{rule}'.",
              "Подавление ссылается на неизвестное правило '{rule}'."}},
            {"lint.suppression.no_reason",
             {"The suppression of '{rule}' needs a non-empty reason=\"...\".",
              "Подавление '{rule}' требует непустого reason=\"...\"."}},
            {"lint.suppression.unsupported",
             {"Unsupported suppression directive '{directive}'; mass disabling "
              "is not available in v1.",
              "Неподдерживаемая директива подавления '{directive}'; массовое "
              "отключение в v1 недоступно."}},
            {"lint.suppression.inapplicable",
             {"The suppression of '{rule}' is not applicable here: the rule is "
              "disabled for this file.",
              "Подавление '{rule}' неприменимо: правило для этого файла "
              "отключено."}},
            {"lint.suppression.stale",
             {"The suppression of '{rule}' hides nothing; the area was fully "
              "checked.",
              "Подавление '{rule}' ничего не скрывает; область проверена "
              "полностью."}},
            {"lint.suppression.malformed",
             {"Malformed suppression: expected 'lint:ignore-next[-line] <rule> "
              "reason=\"...\"'.",
              "Некорректное подавление: ожидается 'lint:ignore-next[-line] "
              "<rule> reason=\"...\"'."}},
        };
        auto it = table.find(std::string(rule) + "." + std::string(key));
        return it == table.end() ? nullptr : &it->second;
    }

    [[nodiscard]] inline std::string render_message(
        std::string_view                                        rule,
        std::string_view                                        key,
        std::vector<std::pair<std::string, std::string>> const& args,
        std::string_view                                        lang
    )
    {
        auto const* t = find_template(rule, key);
        if (!t)
        {
            return std::string(rule) + "." + std::string(key);
        }
        std::string_view tpl = lang == "ru" ? t->ru : t->en;
        std::string      out;
        for (std::size_t i = 0; i < tpl.size(); ++i)
        {
            if (tpl[i] == '{')
            {
                auto close = tpl.find('}', i);
                if (close != std::string_view::npos)
                {
                    auto name = tpl.substr(i + 1, close - i - 1);
                    auto it   = std::ranges::find_if(
                        args,
                        [&](auto const& a)
                        {
                            return a.first == name;
                        }
                    );
                    out += it != args.end()
                               ? it->second
                               : std::string(tpl.substr(i, close - i + 1));
                    i = close;
                    continue;
                }
            }
            out.push_back(tpl[i]);
        }
        return out;
    }

    // ───────────────────────── model ─────────────────────────

    struct FileData
    {
        std::string     path;
        std::string     sha256;
        std::string     bytes;
        text::LineIndex lines;
    };

    struct Result
    {
        Candidate                candidate;
        Severity                 severity = Severity::Warning;
        std::string              fingerprint;
        std::uint32_t            ordinal = 0;
        std::vector<std::string> programs;
        std::string              dialect;
        // baseline: new | accepted | escalated | expired | changed-target
        std::string baseline = "new";
        bool service = false;  // lunalint's own notice (suppression problems)
    };

    struct CoverageRow
    {
        std::string   rule;
        std::string   program;
        std::uint64_t requested = 0, complete = 0, partial = 0, unavailable = 0;
        bool          unknown_scope = false;
    };

    struct Suppressed
    {
        std::string rule;
        Span        primary;
        std::string reason;
        std::string fingerprint;
    };

    struct LanguageEntry
    {
        std::uint32_t file = 0;
        std::string   program;
        LangDiag      diag;
    };

    struct Report
    {
        std::vector<FileData>      files;
        std::vector<Result>        results;
        std::vector<CoverageRow>   coverage;
        std::vector<Gap>           gaps;
        std::vector<LanguageEntry> language;
        std::vector<Suppressed>    suppressed;
        std::vector<std::string>   selection;
        std::vector<std::string>   programs;
        std::string                mode = "project";  // project | ad-hoc
        std::vector<std::string>   file_filter;
        bool                       filtered = false;
        std::string status = "complete";  // complete | partial | cancelled
        std::size_t accepted_by_baseline = 0;

        [[nodiscard]] std::pair<std::size_t, std::size_t> line_col(Span s) const
        {
            auto const& f = files.at(s.file);
            auto line     = f.lines.line_of(static_cast<std::size_t>(s.begin));
            return {
                line + 1,
                text::scalar_column(
                    f.bytes,
                    f.lines,
                    static_cast<std::size_t>(s.begin)
                )
            };
        }
    };

    // ───────────────────────── fingerprint & order ─────────────────────────

    // Coordinates, translated text, severity and absolute directories are not
    // part of the key (§15.2).
    [[nodiscard]] inline std::string fingerprint_of(Candidate const& c)
    {
        std::string seed = std::format(
            "{}@{}|{}|{}|{}|{}",
            c.rule,
            c.rule_version,
            c.owner,
            c.anchor,
            c.context,
            c.message
        );
        for (auto const& [k, v] : c.arguments)
        {
            if (k != "line" && k != "count" && k != "width")
            {
                seed += "|" + k + "=" + v;
            }
        }
        return text::sha256_hex(seed).substr(0, 16);
    }

    [[nodiscard]] inline auto canonical_key(Report const& r, Result const& x)
    {
        auto const& c = x.candidate;
        return std::make_tuple(
            r.files.at(c.primary.file).path,
            c.primary.begin,
            c.primary.end,
            c.rule,
            c.anchor,
            c.condition,
            c.context,
            c.message
        );
    }

    inline void canonicalize(Report& r)
    {
        std::ranges::stable_sort(
            r.results,
            [&](Result const& a, Result const& b)
            {
                return canonical_key(r, a) < canonical_key(r, b);
            }
        );
        // Ordinals make identical fingerprints one-to-one matchable.
        std::map<std::pair<std::uint32_t, std::string>, std::uint32_t> seen;
        for (auto& x : r.results)
        {
            x.ordinal = seen[{x.candidate.primary.file, x.fingerprint}]++;
        }
        std::ranges::sort(
            r.coverage,
            [](CoverageRow const& a, CoverageRow const& b)
            {
                return std::tie(a.rule, a.program)
                       < std::tie(b.rule, b.program);
            }
        );
        std::ranges::stable_sort(
            r.gaps,
            [&](Gap const& a, Gap const& b)
            {
                return std::make_tuple(
                           a.rule,
                           a.program,
                           a.scope,
                           static_cast<int>(a.reason),
                           a.dependency
                       )
                       < std::make_tuple(
                           b.rule,
                           b.program,
                           b.scope,
                           static_cast<int>(b.reason),
                           b.dependency
                       );
            }
        );
        auto same = [](Gap const& a, Gap const& b)
        {
            return a.rule == b.rule && a.program == b.program
                   && a.scope == b.scope && a.reason == b.reason
                   && a.dependency == b.dependency;
        };
        r.gaps.erase(
            std::unique(r.gaps.begin(), r.gaps.end(), same),
            r.gaps.end()
        );
        std::ranges::stable_sort(
            r.language,
            [&](LanguageEntry const& a, LanguageEntry const& b)
            {
                return std::make_tuple(
                           r.files.at(a.file).path,
                           a.diag.begin,
                           a.diag.code,
                           a.diag.message,
                           a.program
                       )
                       < std::make_tuple(
                           r.files.at(b.file).path,
                           b.diag.begin,
                           b.diag.code,
                           b.diag.message,
                           b.program
                       );
            }
        );
    }

    // ───────────────────────── suppressions (§15.3) ─────────────────────────

    struct Suppression
    {
        std::uint32_t file = 0;
        std::string   rule;
        std::string   reason;
        bool          next_line = false;
        Span          comment;
        std::uint64_t target_begin = 0, target_end = 0;
        bool          valid = true;
        bool          used  = false;
        std::string   notice_key;  // when invalid
        std::vector<std::pair<std::string, std::string>> notice_args;
    };

    [[nodiscard]] inline std::vector<Suppression> scan_suppressions(
        UnitView const& u,
        Registry const& reg
    )
    {
        std::vector<Suppression> out;
        if (!u.tokens_exact)
        {
            return out;
        }
        auto const& bytes = u.bytes;

        auto target_construct = [&](
                                    std::size_t after_idx
                                ) -> std::pair<std::uint64_t, std::uint64_t>
        {
            std::size_t i = after_idx;
            while (i < u.tokens.size())
            {
                auto c = u.tokens[i].cls;
                if (c == TokClass::Whitespace || c == TokClass::NewLine
                    || c == TokClass::LineComment
                    || c == TokClass::BlockComment)
                {
                    ++i;
                }
                else
                {
                    break;
                }
            }
            if (i >= u.tokens.size())
            {
                return {0, 0};
            }
            std::uint64_t begin = u.tokens[i].begin;
            int           depth = 0;
            for (; i < u.tokens.size(); ++i)
            {
                auto const& t = u.tokens[i];
                auto        txt =
                    std::string_view(bytes).substr(t.begin, t.end - t.begin);
                if (t.cls == TokClass::OpenBrace
                    || (t.cls == TokClass::Punct && (txt == "(" || txt == "[")))
                {
                    ++depth;
                }
                else if (
                    t.cls == TokClass::CloseBrace
                    || (t.cls == TokClass::Punct && (txt == ")" || txt == "]"))
                )
                {
                    --depth;
                    if (depth <= 0 && t.cls == TokClass::CloseBrace)
                    {
                        return {begin, t.end};
                    }
                }
                else if (depth == 0 && t.cls == TokClass::Punct && txt == ";")
                {
                    return {begin, t.end};
                }
            }
            return {begin, bytes.size()};
        };

        for (std::size_t i = 0; i < u.tokens.size(); ++i)
        {
            auto const& t = u.tokens[i];
            if (t.cls != TokClass::LineComment
                && t.cls != TokClass::BlockComment)
            {
                continue;
            }
            auto body =
                std::string_view(bytes).substr(t.begin, t.end - t.begin);
            auto pos = body.find("lint:");
            if (pos == std::string_view::npos)
            {
                continue;
            }
            auto        rest = body.substr(pos + 5);
            Suppression s;
            s.file    = u.file;
            s.comment = Span{u.file, t.begin, t.end};

            auto word_end  = rest.find_first_of(" \t\r\n*");
            auto directive = rest.substr(0, word_end);
            if (directive != "ignore-next" && directive != "ignore-next-line")
            {
                s.valid       = false;
                s.notice_key  = directive.starts_with("ignore") ? "unsupported"
                                                                : "malformed";
                s.notice_args = {
                    {"directive", "lint:" + std::string(directive)}
                };
                out.push_back(std::move(s));
                continue;
            }
            s.next_line = directive == "ignore-next-line";
            auto args   = word_end == std::string_view::npos
                              ? std::string_view{}
                              : rest.substr(word_end);
            while (!args.empty()
                   && (args.front() == ' ' || args.front() == '\t'))
            {
                args.remove_prefix(1);
            }
            auto id_end = args.find_first_of(" \t\r\n*");
            s.rule      = std::string(args.substr(0, id_end));
            auto tail = id_end == std::string_view::npos ? std::string_view{}
                                                         : args.substr(id_end);
            if (s.rule.empty())
            {
                s.valid      = false;
                s.notice_key = "malformed";
                out.push_back(std::move(s));
                continue;
            }
            if (!reg.find(s.rule))
            {
                s.valid       = false;
                s.notice_key  = "unknown_rule";
                s.notice_args = {{"rule", s.rule}};
                out.push_back(std::move(s));
                continue;
            }
            auto rp = tail.find("reason=\"");
            if (rp != std::string_view::npos)
            {
                auto from = rp + 8;
                auto to   = tail.find('"', from);
                if (to != std::string_view::npos)
                {
                    s.reason = std::string(tail.substr(from, to - from));
                }
            }
            if (s.reason.find_first_not_of(" \t") == std::string::npos)
            {
                s.valid       = false;
                s.notice_key  = "no_reason";
                s.notice_args = {{"rule", s.rule}};
                out.push_back(std::move(s));
                continue;
            }
            if (s.next_line)
            {
                auto line = u.lines.line_of(
                    static_cast<std::size_t>(
                        t.end > t.begin ? t.end - 1 : t.begin
                    )
                );
                if (line + 1 < u.lines.line_count())
                {
                    s.target_begin = u.lines.line_begin(line + 1);
                    s.target_end   = line + 2 < u.lines.line_count()
                                         ? u.lines.line_begin(line + 2)
                                         : bytes.size();
                }
            }
            else
            {
                auto [b, e]    = target_construct(i + 1);
                s.target_begin = b;
                s.target_end   = e;
            }
            out.push_back(std::move(s));
        }
        return out;
    }

    // ───────────────────────── baseline (§15.3) ─────────────────────────

    struct BaselineEntry
    {
        std::string fingerprint, file, rule, severity, evidence, reason,
            expires;
        std::uint32_t            ordinal = 0, rule_version = 1;
        std::vector<std::string> programs;
    };

    struct Baseline
    {
        std::vector<BaselineEntry> entries;
    };

    [[nodiscard]] inline int sev_rank(std::string_view s)
    {
        return s == "error" ? 3 : s == "warning" ? 2 : s == "note" ? 1 : 0;
    }

    [[nodiscard]] inline int ev_rank(std::string_view s)
    {
        return s == "must" ? 3 : s == "witness" ? 2 : s == "possible" ? 1 : 0;
    }

    [[nodiscard]] inline std::optional<Baseline> load_baseline(
        std::string_view text_in,
        std::string&     error
    )
    {
        auto doc = json::parse(text_in);
        if (!doc)
        {
            error = std::format(
                "invalid JSON at byte {}: {}",
                doc.error.offset,
                doc.error.message
            );
            return std::nullopt;
        }
        auto const& j = *doc.value;
        auto const* s = j.find("schema");
        auto const* e = j.find("entries");
        if (!s || !s->is_int() || s->as_int() != 1 || !e || !e->is_array())
        {
            error = "not a LunaLint baseline v1 document";
            return std::nullopt;
        }
        Baseline b;
        for (auto const& x : e->items())
        {
            BaselineEntry be;
            be.fingerprint =
                x.find("fingerprint") ? x.find("fingerprint")->str_or("") : "";
            be.file = x.find("file") ? x.find("file")->str_or("") : "";
            be.rule = x.find("rule") ? x.find("rule")->str_or("") : "";
            be.severity =
                x.find("severity") ? x.find("severity")->str_or("") : "";
            be.evidence =
                x.find("evidence") ? x.find("evidence")->str_or("") : "";
            be.reason  = x.find("reason") ? x.find("reason")->str_or("") : "";
            be.expires = x.find("expires") ? x.find("expires")->str_or("") : "";
            be.ordinal =
                x.find("ordinal")
                    ? static_cast<std::uint32_t>(x.find("ordinal")->as_int())
                    : 0;
            be.rule_version = x.find("rule_version")
                                  ? static_cast<std::uint32_t>(
                                        x.find("rule_version")->as_int(1)
                                    )
                                  : 1;
            if (auto const* p = x.find("programs"); p && p->is_array())
            {
                for (auto const& v : p->items())
                {
                    be.programs.push_back(v.str_or(""));
                }
            }
            if (be.fingerprint.empty() || be.file.empty())
            {
                error = "baseline entry without fingerprint or file";
                return std::nullopt;
            }
            b.entries.push_back(std::move(be));
        }
        return b;
    }

    [[nodiscard]] inline bool valid_date(std::string_view d)
    {
        if (d.size() != 10 || d[4] != '-' || d[7] != '-')
        {
            return false;
        }
        for (std::size_t i = 0; i < 10; ++i)
        {
            if (i != 4 && i != 7 && !(d[i] >= '0' && d[i] <= '9'))
            {
                return false;
            }
        }
        return true;
    }

    // One-to-one matching: the n-th result of a group pairs with the n-th
    // entry. Escalation, a new program, a new rule version or an expired entry
    // keep the result visible.
    inline void apply_baseline(
        Report&            r,
        Baseline const&    b,
        std::string const& today
    )
    {
        std::map<
            std::pair<std::string, std::string>,
            std::vector<BaselineEntry const*>>
            groups;
        for (auto const& e : b.entries)
        {
            groups[{e.file, e.fingerprint}].push_back(&e);
        }
        for (auto& [_, v] : groups)
        {
            std::ranges::sort(
                v,
                {},
                [](BaselineEntry const* e)
                {
                    return e->ordinal;
                }
            );
        }

        for (auto& x : r.results)
        {
            if (x.service)
            {
                continue;
            }
            auto it = groups.find(
                {r.files.at(x.candidate.primary.file).path, x.fingerprint}
            );
            if (it == groups.end() || x.ordinal >= it->second.size())
            {
                x.baseline = "new";
                continue;
            }
            auto const& e = *it->second[x.ordinal];
            if (!e.expires.empty() && !today.empty() && e.expires < today)
            {
                x.baseline = "expired";
                continue;
            }
            if (sev_rank(to_string(x.severity)) > sev_rank(e.severity))
            {
                x.baseline = "escalated";
                continue;
            }
            if (ev_rank(to_string(x.candidate.evidence)) > ev_rank(e.evidence))
            {
                x.baseline = "escalated";
                continue;
            }
            if (x.candidate.rule_version != e.rule_version)
            {
                x.baseline = "changed-rule";
                continue;
            }
            bool new_target = std::ranges::any_of(
                x.programs,
                [&](std::string const& p)
                {
                    return !e.programs.empty()
                           && std::ranges::find(e.programs, p)
                                  == e.programs.end();
                }
            );
            if (new_target)
            {
                x.baseline = "changed-target";
                continue;
            }
            x.baseline = "accepted";
        }
    }

    // ───────────────────────── JSON v1 (§15.1) ─────────────────────────

    [[nodiscard]] inline json::Value span_json(Span s)
    {
        auto a = json::Value::array();
        a.push(s.file);
        a.push(s.begin);
        a.push(s.end);
        return a;
    }

    [[nodiscard]] inline json::Value to_json(Report const& r)
    {
        auto doc = json::Value::object();
        doc.set("schema", 1);
        auto tool = json::Value::object();
        tool.set("name", "lunalint");
        tool.set("version", std::string(lunalint_version));
        tool.set("unicode_profile", std::string(text::unicode_profile));
        doc.set("tool", std::move(tool));

        auto files = json::Value::array();
        for (auto const& f : r.files)
        {
            auto o = json::Value::object();
            o.set("path", f.path);
            o.set("sha256", f.sha256);
            files.push(std::move(o));
        }
        doc.set("files", std::move(files));

        auto results = json::Value::array();
        for (auto const& x : r.results)
        {
            auto const& c = x.candidate;
            auto        o = json::Value::object();
            o.set("rule", c.rule);
            o.set("rule_version", c.rule_version);
            o.set("message", c.message);
            auto args = json::Value::object();
            for (auto const& [k, v] : c.arguments)
            {
                args.set(k, v);
            }
            o.set("arguments", std::move(args));
            o.set("severity", std::string(to_string(x.severity)));
            o.set("evidence", std::string(to_string(c.evidence)));
            o.set(
                "condition",
                c.condition.empty() ? json::Value(nullptr)
                                    : json::Value(c.condition)
            );
            o.set("primary", span_json(c.primary));
            auto progs = json::Value::array();
            for (auto const& p : x.programs)
            {
                progs.push(p);
            }
            o.set("programs", std::move(progs));
            o.set("dialect", x.dialect);
            o.set("anchor", c.anchor);
            o.set("fingerprint", x.fingerprint);
            o.set("ordinal", x.ordinal);
            if (x.service)
            {
                o.set("service", true);
            }
            if (x.baseline != "new")
            {
                o.set("baseline", x.baseline);
            }
            auto trace = json::Value::array();
            for (auto const& t : c.trace)
            {
                auto s = json::Value::object();
                s.set("kind", t.kind);
                s.set("at", span_json(t.at));
                trace.push(std::move(s));
            }
            o.set("trace", std::move(trace));
            auto as = json::Value::array();
            for (auto const& a : c.assumptions)
            {
                as.push(a);
            }
            o.set("assumptions", std::move(as));
            auto fixes = json::Value::array();
            for (auto const& f : c.fixes)
            {
                auto fo = json::Value::object();
                fo.set("class", std::string(to_string(f.klass)));
                fo.set("group", f.group_id);
                auto edits = json::Value::array();
                for (auto const& e : f.edits)
                {
                    auto eo = json::Value::object();
                    eo.set("at", span_json(Span{e.file, e.begin, e.end}));
                    eo.set("expected_sha256", e.expected_sha256);
                    eo.set("replacement", e.replacement);
                    edits.push(std::move(eo));
                }
                fo.set("edits", std::move(edits));
                auto pre = json::Value::array();
                for (auto const& p : f.preconditions)
                {
                    pre.push(p);
                }
                fo.set("preconditions", std::move(pre));
                fixes.push(std::move(fo));
            }
            o.set("fixes", std::move(fixes));
            results.push(std::move(o));
        }
        doc.set("results", std::move(results));

        auto cov = json::Value::array();
        for (auto const& c : r.coverage)
        {
            auto o = json::Value::object();
            o.set("rule", c.rule);
            o.set("program", c.program);
            o.set("requested", c.requested);
            o.set("complete", c.complete);
            o.set("partial", c.partial);
            o.set("unavailable", c.unavailable);
            o.set("unknown_scope", c.unknown_scope);
            cov.push(std::move(o));
        }
        doc.set("coverage", std::move(cov));

        auto sel = json::Value::array();
        for (auto const& s : r.selection)
        {
            sel.push(s);
        }
        doc.set("selection", std::move(sel));
        doc.set("status", r.status);

        auto gaps = json::Value::array();
        for (auto const& g : r.gaps)
        {
            auto o = json::Value::object();
            o.set("rule", g.rule);
            o.set("program", g.program);
            o.set("scope", g.scope);
            o.set("reason", std::string(to_string(g.reason)));
            o.set("dependency", g.dependency);
            o.set("action", g.action);
            gaps.push(std::move(o));
        }
        doc.set("gaps", std::move(gaps));

        auto lang = json::Value::array();
        for (auto const& l : r.language)
        {
            auto o = json::Value::object();
            o.set("category", "language");
            o.set("severity", l.diag.severity);
            o.set("code", l.diag.code);
            o.set("message", l.diag.message);
            o.set("program", l.program);
            if (l.diag.ranged)
            {
                o.set(
                    "primary",
                    span_json(Span{l.file, l.diag.begin, l.diag.end})
                );
            }
            else
            {
                o.set("file", l.file);
            }
            lang.push(std::move(o));
        }
        doc.set("language", std::move(lang));

        auto sup = json::Value::array();
        for (auto const& s : r.suppressed)
        {
            auto o = json::Value::object();
            o.set("rule", s.rule);
            o.set("primary", span_json(s.primary));
            o.set("reason", s.reason);
            o.set("fingerprint", s.fingerprint);
            sup.push(std::move(o));
        }
        doc.set("suppressed", std::move(sup));

        auto scope = json::Value::object();
        scope.set("mode", r.mode);
        scope.set("filtered", r.filtered);
        auto ff = json::Value::array();
        for (auto const& f : r.file_filter)
        {
            ff.push(f);
        }
        scope.set("files", std::move(ff));
        auto pp = json::Value::array();
        for (auto const& p : r.programs)
        {
            pp.push(p);
        }
        scope.set("programs", std::move(pp));
        doc.set("scope", std::move(scope));
        return doc;
    }

    // ───────────────────────── human text ─────────────────────────

    struct TextOptions
    {
        std::string lang          = "en";
        bool        color         = false;
        bool        show_baseline = false;
    };

    [[nodiscard]] inline std::string to_text(
        Report const&      r,
        TextOptions const& o
    )
    {
        std::string out;
        auto const  c_reset   = o.color ? "\x1b[0m" : "";
        auto        sev_color = [&](Severity s) -> char const*
        {
            if (!o.color)
            {
                return "";
            }
            return s == Severity::Error     ? "\x1b[1;31m"
                   : s == Severity::Warning ? "\x1b[1;33m"
                                            : "\x1b[1;36m";
        };

        for (auto const& l : r.language)
        {
            auto const& f = r.files.at(l.file);
            if (l.diag.ranged)
            {
                auto [ln, col] =
                    r.line_col(Span{l.file, l.diag.begin, l.diag.end});
                out += std::format(
                    "{}:{}:{}  {}  language  {} [{}]\n",
                    f.path,
                    ln,
                    col,
                    l.diag.severity,
                    l.diag.message,
                    l.diag.code
                );
            }
            else
            {
                out += std::format(
                    "{}  {}  language  {} [{}]\n",
                    f.path,
                    l.diag.severity,
                    l.diag.message,
                    l.diag.code
                );
            }
        }

        for (auto const& x : r.results)
        {
            auto const& c  = x.candidate;
            auto const& f  = r.files.at(c.primary.file);
            auto [ln, col] = r.line_col(c.primary);
            auto msg       = render_message(
                x.service ? "lint.suppression" : c.rule,
                c.message,
                c.arguments,
                o.lang
            );
            out += std::format(
                "{}:{}:{}  {}{}{}  {}\n  {}\n",
                f.path,
                ln,
                col,
                sev_color(x.severity),
                to_string(x.severity),
                c_reset,
                x.service ? "lint.suppression" : c.rule,
                msg
            );
            if (!c.condition.empty())
            {
                out += std::format("   when {}\n", c.condition);
            }
            for (auto const& t : c.trace)
            {
                auto [tl, tc] = r.line_col(t.at);
                out += std::format("   {:>4}:{:<3} {}\n", tl, tc, t.kind);
            }
            if (!c.fixes.empty())
            {
                out += std::format(
                    "   fix: {} ({} edit(s))\n",
                    to_string(c.fixes.front().klass),
                    c.fixes.front().edits.size()
                );
            }
            if (o.show_baseline && x.baseline != "new")
            {
                out += std::format("   baseline: {}\n", x.baseline);
            }
        }
        return out;
    }
}  // namespace lunalint::report
