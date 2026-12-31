export module light.driver.config;

import std;
import light.cg;

export namespace light::driver
{

    namespace cg = light::codegen;

    // ─── Flexible Build Profiles, Platforms, and Diagnostic Formats ─────────

    enum class BuildProfile : std::uint8_t
    {
        Custom = 0,
        Debug,
        Release,
        ReleaseMax,
        Size,
        Win11Native,
        NextOSKernel,
    };

    enum class TargetPlatform : std::uint8_t
    {
        Win11 = 0,
        NextOS,
        Linux,
        Baremetal,
    };

    enum class StdlibMode : std::uint8_t
    {
        Auto = 0,
        Win11,
        NextOS,
        CoreOnly,
        None,
    };

    enum class DiagFormat : std::uint8_t
    {
        Text = 0,
        Json,
        Gelly,
    };

    struct PassConfig
    {
        bool          enable_inlining      = true;
        bool          enable_slp_vectorize = true;
        bool          enable_gvn           = true;
        bool          enable_licm          = true;
        bool          enable_sroa          = true;
        bool          enable_tail_call     = true;
        bool          verify_ir            = true;
        std::uint32_t inline_threshold     = 225;
    };

    struct ModuleMapping
    {
        std::string module_name;
        std::string bmi_path;
    };

    struct ModuleDepInfo
    {
        std::string              source_path;
        std::string              provides;  // module name if `export module X;`
        bool                     is_interface = false;
        bool                     is_partition = false;
        std::vector<std::string> imports;           // all `import Y;`
        std::vector<std::string> exported_imports;  // `export import Y;`
        std::uint64_t            content_hash = 0;
    };

    // ─── FNV-1a 64-bit Deterministic Hash (Cache Keys & Content Hashing) ────

    [[nodiscard]] inline std::uint64_t fnv1a_64(
        std::string_view data,
        std::uint64_t    seed = 14'695'981'039'346'656'037ull
    ) noexcept
    {
        std::uint64_t h = seed;
        for (unsigned char c : data)
        {
            h ^= static_cast<std::uint64_t>(c);
            h *= 1'099'511'628'211ull;
        }
        return h;
    }

    [[nodiscard]] inline std::uint64_t fnv1a_64_bytes(
        std::span<std::uint8_t const> data,
        std::uint64_t                 seed = 14'695'981'039'346'656'037ull
    ) noexcept
    {
        std::uint64_t h = seed;
        for (std::uint8_t b : data)
        {
            h ^= static_cast<std::uint64_t>(b);
            h *= 1'099'511'628'211ull;
        }
        return h;
    }

    [[nodiscard]] inline std::string hex64(std::uint64_t v)
    {
        return std::format("{:016x}", v);
    }

    // ─── JSON Escaping Utility ──────────────────────────────────────────────

    [[nodiscard]] inline std::string json_escape(std::string_view s)
    {
        std::string out;
        out.reserve(s.size() + 8);
        for (char c : s)
        {
            switch (c)
            {
                case '"':
                    out += "\\\"";
                    break;
                case '\\':
                    out += "\\\\";
                    break;
                case '\n':
                    out += "\\n";
                    break;
                case '\r':
                    out += "\\r";
                    break;
                case '\t':
                    out += "\\t";
                    break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        out += std::format(
                            "\\u{:04x}",
                            static_cast<unsigned>(static_cast<unsigned char>(c))
                        );
                    }
                    else
                    {
                        out.push_back(c);
                    }
                    break;
            }
        }
        return out;
    }

    // ─── Enum Parsers & Stringifiers ────────────────────────────────────────

    [[nodiscard]] inline std::optional<BuildProfile> parse_build_profile(
        std::string_view s
    ) noexcept
    {
        if (s == "debug")
        {
            return BuildProfile::Debug;
        }
        if (s == "release")
        {
            return BuildProfile::Release;
        }
        if (s == "release-max" || s == "max")
        {
            return BuildProfile::ReleaseMax;
        }
        if (s == "size" || s == "minsize")
        {
            return BuildProfile::Size;
        }
        if (s == "win11" || s == "win11-native")
        {
            return BuildProfile::Win11Native;
        }
        if (s == "nextos" || s == "nextos-kernel")
        {
            return BuildProfile::NextOSKernel;
        }
        if (s == "custom")
        {
            return BuildProfile::Custom;
        }
        return std::nullopt;
    }

    [[nodiscard]] inline char const* build_profile_name(BuildProfile p) noexcept
    {
        switch (p)
        {
            case BuildProfile::Custom:
                return "custom";
            case BuildProfile::Debug:
                return "debug";
            case BuildProfile::Release:
                return "release";
            case BuildProfile::ReleaseMax:
                return "release-max";
            case BuildProfile::Size:
                return "size";
            case BuildProfile::Win11Native:
                return "win11-native";
            case BuildProfile::NextOSKernel:
                return "nextos-kernel";
        }
        return "custom";
    }

    [[nodiscard]] inline std::optional<TargetPlatform> parse_target_platform(
        std::string_view s
    ) noexcept
    {
        if (s == "win11" || s == "windows" || s == "win64")
        {
            return TargetPlatform::Win11;
        }
        if (s == "nextos")
        {
            return TargetPlatform::NextOS;
        }
        if (s == "linux")
        {
            return TargetPlatform::Linux;
        }
        if (s == "baremetal")
        {
            return TargetPlatform::Baremetal;
        }
        return std::nullopt;
    }

    [[nodiscard]] inline char const* target_platform_name(
        TargetPlatform p
    ) noexcept
    {
        switch (p)
        {
            case TargetPlatform::Win11:
                return "win11";
            case TargetPlatform::NextOS:
                return "nextos";
            case TargetPlatform::Linux:
                return "linux";
            case TargetPlatform::Baremetal:
                return "baremetal";
        }
        return "win11";
    }

    [[nodiscard]] inline std::optional<StdlibMode> parse_stdlib_mode(
        std::string_view s
    ) noexcept
    {
        if (s == "auto")
        {
            return StdlibMode::Auto;
        }
        if (s == "win11")
        {
            return StdlibMode::Win11;
        }
        if (s == "nextos")
        {
            return StdlibMode::NextOS;
        }
        if (s == "core")
        {
            return StdlibMode::CoreOnly;
        }
        if (s == "none")
        {
            return StdlibMode::None;
        }
        return std::nullopt;
    }

    [[nodiscard]] inline char const* stdlib_mode_name(StdlibMode m) noexcept
    {
        switch (m)
        {
            case StdlibMode::Auto:
                return "auto";
            case StdlibMode::Win11:
                return "win11";
            case StdlibMode::NextOS:
                return "nextos";
            case StdlibMode::CoreOnly:
                return "core";
            case StdlibMode::None:
                return "none";
        }
        return "auto";
    }

    [[nodiscard]] inline std::optional<DiagFormat> parse_diag_format(
        std::string_view s
    ) noexcept
    {
        if (s == "text")
        {
            return DiagFormat::Text;
        }
        if (s == "json")
        {
            return DiagFormat::Json;
        }
        if (s == "gelly")
        {
            return DiagFormat::Gelly;
        }
        return std::nullopt;
    }

    // ─── Fast C++26 Module Dependency Scanner (P1689 + Gelly) ───────────────
    // Scans `export module X;`, `module X;`, `import Y;`, `export import Y;`
    // while properly skipping line/block comments and string literals.

    [[nodiscard]] inline ModuleDepInfo scan_module_deps(
        std::string_view source_path,
        std::string_view text
    )
    {
        ModuleDepInfo info{};
        info.source_path  = std::string(source_path);
        info.content_hash = fnv1a_64(text);

        auto is_ident = [](char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                   || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ':'
                   || c == '/';
        };

        // Tokenize top-level words & semicolons, skipping comments & string
        // literals.
        std::vector<std::string_view> toks;
        std::size_t                   i = 0;
        std::size_t const             n = text.size();
        while (i < n)
        {
            char c = text[i];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                ++i;
                continue;
            }
            if (c == '/' && i + 1 < n && text[i + 1] == '/')
            {
                i += 2;
                while (i < n && text[i] != '\n')
                {
                    ++i;
                }
                continue;
            }
            if (c == '/' && i + 1 < n && text[i + 1] == '*')
            {
                i += 2;
                while (i + 1 < n && !(text[i] == '*' && text[i + 1] == '/'))
                {
                    ++i;
                }
                if (i + 1 < n)
                {
                    i += 2;
                }
                continue;
            }
            if (c == '"' || c == '\'')
            {
                char quote = c;
                ++i;
                while (i < n && text[i] != quote)
                {
                    if (text[i] == '\\' && i + 1 < n)
                    {
                        i += 2;
                    }
                    else
                    {
                        ++i;
                    }
                }
                if (i < n)
                {
                    ++i;
                }
                toks.push_back("<str>");
                continue;
            }
            if (c == ';' || c == '{' || c == '}')
            {
                toks.push_back(text.substr(i, 1));
                ++i;
                continue;
            }
            if (is_ident(c))
            {
                std::size_t start = i;
                while (i < n && is_ident(text[i]))
                {
                    if (text[i] == '/' && i + 1 < n
                        && (text[i + 1] == '/' || text[i + 1] == '*'))
                    {
                        break;
                    }
                    ++i;
                }
                toks.push_back(text.substr(start, i - start));
                continue;
            }
            ++i;
        }

        int brace_depth = 0;
        for (std::size_t t = 0; t < toks.size(); ++t)
        {
            if (toks[t] == "{")
            {
                ++brace_depth;
                continue;
            }
            if (toks[t] == "}")
            {
                if (brace_depth > 0)
                {
                    --brace_depth;
                }
                continue;
            }
            if (brace_depth > 0)
            {
                continue;
            }

            bool        is_export = false;
            std::size_t k         = t;
            if (toks[k] == "export" && k + 1 < toks.size())
            {
                is_export = true;
                ++k;
            }

            if (toks[k] == "module" && k + 1 < toks.size())
            {
                // `module;` (global module fragment) or `module :private;` ->
                // skip
                if (toks[k + 1] == ";" || toks[k + 1] == ":private")
                {
                    t = k + 1;
                    continue;
                }
                if (info.provides.empty())
                {
                    info.provides     = std::string(toks[k + 1]);
                    info.is_interface = is_export;
                    info.is_partition =
                        info.provides.find(':') != std::string::npos;
                }
                t = k + 1;
            }
            else if (toks[k] == "import" && k + 1 < toks.size())
            {
                std::string_view target = toks[k + 1];
                if (target != ";" && target != "<str>")
                {
                    std::string imp(target);
                    if (std::find(info.imports.begin(), info.imports.end(), imp)
                        == info.imports.end())
                    {
                        info.imports.push_back(imp);
                    }
                    if (is_export
                        && std::find(
                               info.exported_imports.begin(),
                               info.exported_imports.end(),
                               imp
                           ) == info.exported_imports.end())
                    {
                        info.exported_imports.push_back(imp);
                    }
                }
                t = k + 1;
            }
        }

        return info;
    }

    // ─── Response File (@args.rsp) Expander ─────────────────────────────────

    [[nodiscard]] inline std::vector<std::string> parse_response_text(
        std::string_view text
    )
    {
        std::vector<std::string> out;
        std::size_t              i = 0;
        std::size_t const        n = text.size();
        while (i < n)
        {
            while (i < n
                   && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r'
                       || text[i] == '\n'))
            {
                ++i;
            }
            if (i >= n)
            {
                break;
            }
            if (text[i] == '#')
            {
                while (i < n && text[i] != '\n')
                {
                    ++i;
                }
                continue;
            }
            std::string arg;
            if (text[i] == '"')
            {
                ++i;
                while (i < n && text[i] != '"')
                {
                    if (text[i] == '\\' && i + 1 < n)
                    {
                        arg.push_back(text[i + 1]);
                        i += 2;
                    }
                    else
                    {
                        arg.push_back(text[i++]);
                    }
                }
                if (i < n)
                {
                    ++i;
                }
            }
            else
            {
                while (i < n && text[i] != ' ' && text[i] != '\t'
                       && text[i] != '\r' && text[i] != '\n')
                {
                    arg.push_back(text[i++]);
                }
            }
            if (!arg.empty())
            {
                out.push_back(std::move(arg));
            }
        }
        return out;
    }

    // ─── Key=Value Config File Parser (--config=lunac.cfg) ──────────────────

    [[nodiscard]] inline std::vector<std::pair<std::string, std::string>>
    parse_config_kv(std::string_view text)
    {
        std::vector<std::pair<std::string, std::string>> entries;
        std::size_t                                      pos = 0;
        while (pos < text.size())
        {
            std::size_t nl = text.find('\n', pos);
            if (nl == std::string_view::npos)
            {
                nl = text.size();
            }
            std::string_view line = text.substr(pos, nl - pos);
            pos                   = nl + 1;

            auto trim = [](std::string_view sv) noexcept
            {
                while (!sv.empty()
                       && (sv.front() == ' ' || sv.front() == '\t'
                           || sv.front() == '\r'))
                {
                    sv.remove_prefix(1);
                }
                while (!sv.empty()
                       && (sv.back() == ' ' || sv.back() == '\t'
                           || sv.back() == '\r'))
                {
                    sv.remove_suffix(1);
                }
                return sv;
            };

            line = trim(line);
            if (line.empty() || line.starts_with('#') || line.starts_with("//"))
            {
                continue;
            }
            std::size_t eq = line.find('=');
            if (eq == std::string_view::npos)
            {
                continue;
            }
            std::string_view k = trim(line.substr(0, eq));
            std::string_view v = trim(line.substr(eq + 1));
            if (!v.empty() && v.front() == '"' && v.back() == '"'
                && v.size() >= 2)
            {
                v = v.substr(1, v.size() - 2);
            }
            if (!k.empty())
            {
                entries.emplace_back(std::string(k), std::string(v));
            }
        }
        return entries;
    }

}  // namespace light::driver
