export module light.driver.diagnostics;

import std;
import light.driver.options;

export namespace light::driver
{
    namespace detail
    {
        struct LineCol
        {
            std::size_t      line = 1;
            std::size_t      col  = 1;
            std::string_view line_text;
        };

        [[nodiscard]] inline LineCol locate_offset(
            std::string_view text,
            std::size_t      offset
        ) noexcept
        {
            if (offset > text.size())
            {
                offset = text.size();
            }
            std::size_t line       = 1;
            std::size_t line_start = 0;
            for (std::size_t i = 0; i < offset; ++i)
            {
                if (text[i] == '\n')
                {
                    ++line;
                    line_start = i + 1;
                }
            }
            std::size_t line_end = text.find('\n', line_start);
            if (line_end == std::string_view::npos)
            {
                line_end = text.size();
            }
            if (line_end > line_start && text[line_end - 1] == '\r')
            {
                --line_end;
            }
            return LineCol{
                line,
                (offset - line_start) + 1,
                text.substr(line_start, line_end - line_start)
            };
        }

        inline void render_diagnostic(
            std::ostream&                                       os,
            diagnostics::DiagnosticEvent const&                 ev,
            std::unordered_map<std::string, std::string> const& sources,
            bool                                                use_color,
            cg::DiagLanguage lang = cg::DiagLanguage::English
        )
        {
            auto const c_reset  = use_color ? "\x1b[0m" : "";
            auto const c_bold   = use_color ? "\x1b[1m" : "";
            auto const c_red    = use_color ? "\x1b[1;31m" : "";
            auto const c_yellow = use_color ? "\x1b[1;33m" : "";
            auto const c_cyan   = use_color ? "\x1b[1;36m" : "";
            auto const c_dim    = use_color ? "\x1b[2m" : "";

            auto const& req     = ev.request;
            auto const  code    = static_cast<std::uint32_t>(req.msg.e_code);
            bool const  is_warn = ev.severity == diagnostics::Severity::Warning;
            bool const  is_note = ev.severity == diagnostics::Severity::Note;

            char const* sev_color =
                is_warn ? c_yellow : (is_note ? c_cyan : c_red);
            char const* sev_label = i18n::severity_label(ev.severity, lang);

            std::string msg_text = ev.message;
            if (msg_text.empty() && !req.arguments.empty())
            {
                for (std::size_t i = 0; i < req.arguments.size(); ++i)
                {
                    if (i > 0)
                    {
                        msg_text += ", ";
                    }
                    msg_text += req.arguments[i];
                }
            }
            if (msg_text.empty())
            {
                msg_text = std::string(
                    i18n::tr(
                        lang,
                        "compilation diagnostic",
                        "диагностика компиляции"
                    )
                );
            }
            else
            {
                msg_text = i18n::localize_diagnostic_message(msg_text, lang);
            }

            std::string const tag   = !ev.stable_id.empty()
                                          ? ev.stable_id
                                          : std::format("E{:08X}", code);
            std::string       badge = tag;
            if (auto const* desc = diagnostics::FindDescriptor(req.msg.e_code);
                desc != nullptr && !desc->symbolic_name.empty())
            {
                badge.push_back(' ');
                badge.append(desc->symbolic_name);
            }

            os << sev_color << sev_label << "[" << badge << "]" << c_reset
               << c_bold << ": " << msg_text << c_reset << "\n";

            auto render_range =
                [&](diagnostics::DiagnosticSourceRange const& rng,
                    std::string_view                          fallback_file,
                    char const*                               caret_color)
            {
                std::string const fname = !rng.filename.empty()
                                              ? rng.filename
                                              : std::string(fallback_file);
                if (fname.empty())
                {
                    return;
                }
                auto it = sources.find(fname);
                if (it != sources.end() && rng.HasOffsets()
                    && rng.begin <= it->second.size())
                {
                    auto const        lc = locate_offset(it->second, rng.begin);
                    std::string const line_num = std::to_string(lc.line);
                    std::string const pad(line_num.size(), ' ');
                    os << c_cyan << "  --> " << c_reset << fname << ":"
                       << lc.line << ":" << lc.col << "\n";
                    os << c_dim << " " << pad << " |\n" << c_reset;
                    os << c_cyan << " " << line_num << " | " << c_reset
                       << lc.line_text << "\n";
                    std::size_t len = 1;
                    if (rng.end > rng.begin)
                    {
                        len = static_cast<std::size_t>(rng.end - rng.begin);
                        if (lc.col - 1 + len > lc.line_text.size())
                        {
                            len = std::max<std::size_t>(
                                1,
                                lc.line_text.size()
                                    - std::min(lc.col - 1, lc.line_text.size())
                            );
                        }
                    }
                    os << c_dim << " " << pad << " | " << c_reset
                       << std::string(lc.col > 0 ? lc.col - 1 : 0, ' ')
                       << caret_color << std::string(len, '^') << c_reset
                       << "\n";
                }
                else if (rng.line > 0)
                {
                    os << c_cyan << "  --> " << c_reset << fname << ":"
                       << rng.line;
                    if (rng.column > 0)
                    {
                        os << ":" << rng.column;
                    }
                    os << "\n";
                }
                else
                {
                    os << c_cyan << "  --> " << c_reset << fname << "\n";
                }
            };

            render_range(req.primary_range, req.filename, sev_color);

            if (!req.note.empty())
            {
                os << c_cyan << "  note: " << c_reset << req.note << "\n";
            }
            if (!req.suggestion.empty())
            {
                os << c_cyan << "  help: " << c_reset << req.suggestion << "\n";
            }
            for (auto const& rel : req.related)
            {
                std::string rel_msg = rel.message;
                if (rel.code != diagnostics::ErrorCode::Unknown)
                {
                    if (auto formatted = diagnostics::FormatDiagnosticMessage(
                            rel.code,
                            req.msg.lang_id,
                            rel.arguments
                        ))
                    {
                        rel_msg = std::move(*formatted);
                    }
                }
                os << c_cyan << "  note" << c_reset
                   << (rel_msg.empty() ? "" : ": " + rel_msg) << "\n";
                render_range(rel.range, {}, c_cyan);
            }
            // Keep the full trace in JSON. In the terminal show the nearest
            // contexts with locations, without reprinting each source line.
            constexpr std::size_t limit = 4;
            for (auto const& tr : req.trace | std::views::take(limit))
            {
                os << c_cyan << "  note: " << c_reset << tr.description;
                auto const& file = tr.range.filename;
                auto it = sources.find(file);
                if (it != sources.end() && tr.range.HasOffsets())
                {
                    auto lc = locate_offset(it->second, tr.range.begin);
                    os << " (" << file << ":" << lc.line << ":" << lc.col << ")";
                }
                os << "\n";
            }
            if (req.trace.size() > limit)
            {
                os << "  ... +" << req.trace.size() - limit
                   << " (--diag-format=json)\n";
            }
        }

    }  // namespace detail

    [[nodiscard]] inline std::string format_diagnostic_json(
        diagnostics::DiagnosticEvent const&                 ev,
        std::unordered_map<std::string, std::string> const& sources,
        cg::DiagLanguage lang = cg::DiagLanguage::English
    )
    {
        char const* sev =
            ev.severity == diagnostics::Severity::Warning ? "warning"
            : ev.severity == diagnostics::Severity::Note  ? "note"
                                                          : "error";
        auto const& req = ev.request;
        std::string tag = !ev.stable_id.empty()
                              ? ev.stable_id
                              : std::format(
                                    "E{:08X}",
                                    static_cast<std::uint32_t>(req.msg.e_code)
                                );
        std::string_view sym_name;
        if (auto const* desc = diagnostics::FindDescriptor(req.msg.e_code);
            desc != nullptr)
        {
            sym_name = desc->symbolic_name;
        }
        auto resolve_loc = [&](diagnostics::DiagnosticSourceRange const& rng,
                               std::string_view fallback_file)
        {
            std::string fname = !rng.filename.empty()
                                    ? rng.filename
                                    : std::string(fallback_file);
            std::size_t line  = rng.line;
            std::size_t col   = rng.column;
            if (!fname.empty() && rng.HasOffsets())
            {
                if (auto it = sources.find(fname);
                    it != sources.end() && rng.begin <= it->second.size())
                {
                    auto lc = detail::locate_offset(it->second, rng.begin);
                    line    = lc.line;
                    col     = lc.col;
                }
            }
            return std::tuple<std::string, std::size_t, std::size_t>{
                std::move(fname),
                line,
                col
            };
        };
        auto [pri_file, line, col] =
            resolve_loc(req.primary_range, req.filename);
        std::string localized =
            i18n::localize_diagnostic_message(ev.message, lang);

        std::string out = std::format(
            "{{\"severity\":\"{}\",\"code\":\"{}\",\"name\":\"{}\",\"message\":"
            "\"{}\",\"file\":\"{}\",\"line\":{},\"col\":{}",
            sev,
            json_escape(tag),
            json_escape(sym_name),
            json_escape(localized),
            json_escape(pri_file),
            line,
            col
        );
        if (!req.note.empty())
        {
            out += std::format(",\"note\":\"{}\"", json_escape(req.note));
        }
        if (!req.suggestion.empty())
        {
            out += std::format(
                ",\"suggestion\":\"{}\"",
                json_escape(req.suggestion)
            );
        }
        if (!req.related.empty())
        {
            out += ",\"related\":[";
            for (std::size_t i = 0; i < req.related.size(); ++i)
            {
                if (i > 0)
                {
                    out += ",";
                }
                auto const& rel     = req.related[i];
                std::string rel_msg = rel.message;
                if (rel.code != diagnostics::ErrorCode::Unknown)
                {
                    if (auto formatted = diagnostics::FormatDiagnosticMessage(
                            rel.code,
                            req.msg.lang_id,
                            rel.arguments
                        ))
                    {
                        rel_msg = std::move(*formatted);
                    }
                }
                auto [rf, rl, rc] = resolve_loc(rel.range, {});
                out += std::format(
                    "{{\"message\":\"{}\",\"file\":\"{}\",\"line\":{},\"col\":{"
                    "}}}",
                    json_escape(rel_msg),
                    json_escape(rf),
                    rl,
                    rc
                );
            }
            out += "]";
        }
        if (!req.trace.empty())
        {
            out += ",\"trace\":[";
            for (std::size_t i = 0; i < req.trace.size(); ++i)
            {
                if (i > 0)
                {
                    out += ",";
                }
                auto const& tr    = req.trace[i];
                auto [tf, tl, tc] = resolve_loc(tr.range, {});
                out += std::format(
                    "{{\"message\":\"{}\",\"file\":\"{}\",\"line\":{},\"col\":{"
                    "}}}",
                    json_escape(tr.description),
                    json_escape(tf),
                    tl,
                    tc
                );
            }
            out += "]";
        }
        out += "}";
        return out;
    }

    [[nodiscard]] inline std::string format_dep_scan_json(
        std::vector<ModuleDepInfo> const& deps
    )
    {
        std::string out = "{\"version\":1,\"abi\":\"npabi\",\"rules\":[";
        for (std::size_t i = 0; i < deps.size(); ++i)
        {
            if (i > 0)
            {
                out += ",";
            }
            auto const& d = deps[i];
            out += std::format(
                "{{\"source\":\"{}\",\"content_hash\":\"{}\",\"is_interface\":{"
                "},\"is_partition\":{}",
                json_escape(d.source_path),
                hex64(d.content_hash),
                d.is_interface ? "true" : "false",
                d.is_partition ? "true" : "false"
            );
            if (!d.provides.empty())
            {
                out += std::format(
                    ",\"provides\":[\"{}\"]",
                    json_escape(d.provides)
                );
            }
            else
            {
                out += ",\"provides\":[]";
            }
            out += ",\"requires\":[";
            for (std::size_t j = 0; j < d.imports.size(); ++j)
            {
                if (j > 0)
                {
                    out += ",";
                }
                out += std::format("\"{}\"", json_escape(d.imports[j]));
            }
            out += "],\"exported_requires\":[";
            for (std::size_t j = 0; j < d.exported_imports.size(); ++j)
            {
                if (j > 0)
                {
                    out += ",";
                }
                out +=
                    std::format("\"{}\"", json_escape(d.exported_imports[j]));
            }
            out += "]}";
        }
        out += "]}";
        return out;
    }
}  // namespace light::driver
