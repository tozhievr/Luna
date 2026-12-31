// RFC-0001 §13.4, §17: .luna-ls.toml (TOML subset: [section], key =
// string|int|float|bool|[strings]).
export module cppls.config;

import std;

export namespace cppls::config
{

    struct Config
    {
        // [server]
        std::string   workers          = "auto";
        std::uint32_t memory_budget_mb = 1536;
        std::string   latency_profile =
            "balanced";  // fast | balanced | thorough | parity
        // [language]
        std::string              standard = "c++26";
        std::vector<std::string> experimental_cpp29;
        // [build]
        std::string              build_provider  = "gelly";  // gelly | manual
        std::string              build_target    = "auto";
        bool                     reuse_gelly_bmi = true;
        std::string              root_module;   // manual: root module
        std::vector<std::string> module_paths;  // manual: module search paths
        std::vector<std::string> flags;         // manual: extra compiler flags
        // [constexpr]
        std::uint64_t constexpr_step_limit = 50'000'000;
        std::uint32_t constexpr_time_ms    = 200;
        std::uint32_t constexpr_memory_mb  = 256;
        // [index]
        bool        index_background = true;
        std::string index_throttle   = "adaptive";
        std::string index_location   = "{cacheDir}/luna-ls/{workspaceHash}";
        // [modules]
        std::string modules_scanner = "gelly";  // gelly | builtin
        bool        ls_bmi          = true;
        // [completion]
        bool          completion_ml = true;
        std::uint32_t ml_budget_ms  = 5;
        // [diagnostics]
        bool                     collapse_instantiation_trace = true;
        std::vector<std::string> analyzers                    = {
            "core",
            "modernize",
            "performance"
        };
        // [inlayHints]
        bool hint_parameter_names  = true;
        bool hint_deduced_types    = true;
        bool hint_consteval_values = true;
        bool hint_reflection       = false;
        // [trust]
        std::string run_build_scripts = "ask";  // never | ask | always
    };

    struct ParseResult
    {
        Config config;
        std::vector<std::string>
            errors;  // "line N: message"; parsing continues past errors
    };

    namespace detail
    {

        [[nodiscard]] inline std::string_view trim(std::string_view s)
        {
            while (
                !s.empty()
                && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
            {
                s.remove_prefix(1);
            }
            while (!s.empty()
                   && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
            {
                s.remove_suffix(1);
            }
            return s;
        }

        // Strips a trailing `# comment` that is outside of a string.
        [[nodiscard]] inline std::string_view strip_comment(std::string_view s)
        {
            bool in_str = false;
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] == '\\' && in_str)
                {
                    ++i;
                    continue;
                }
                if (s[i] == '"')
                {
                    in_str = !in_str;
                }
                else if (s[i] == '#' && !in_str)
                {
                    return s.substr(0, i);
                }
            }
            return s;
        }

        struct Value
        {
            enum class Kind
            {
                String,
                Int,
                Float,
                Bool,
                Array
            } kind = Kind::String;
            std::string              s;
            std::int64_t             i = 0;
            double                   f = 0;
            bool                     b = false;
            std::vector<std::string> arr;
        };

        [[nodiscard]] inline std::optional<std::string> parse_string(
            std::string_view t
        )
        {
            if (t.size() < 2 || t.front() != '"' || t.back() != '"')
            {
                return std::nullopt;
            }
            std::string out;
            for (std::size_t i = 1; i + 1 < t.size(); ++i)
            {
                char c = t[i];
                if (c == '\\' && i + 2 < t.size() + 0)
                {
                    char n = t[++i];
                    switch (n)
                    {
                        case 'n':
                            out += '\n';
                            break;
                        case 't':
                            out += '\t';
                            break;
                        case '\\':
                            out += '\\';
                            break;
                        case '"':
                            out += '"';
                            break;
                        default:
                            return std::nullopt;
                    }
                }
                else if (c == '"')
                {
                    return std::nullopt;  // unescaped quote inside
                }
                else
                {
                    out += c;
                }
            }
            return out;
        }

        [[nodiscard]] inline std::optional<Value> parse_value(
            std::string_view t,
            std::string&     err
        )
        {
            t = trim(t);
            Value v;
            if (t.empty())
            {
                err = "empty value";
                return std::nullopt;
            }
            if (t.front() == '"')
            {
                auto s = parse_string(t);
                if (!s)
                {
                    err = "bad string literal";
                    return std::nullopt;
                }
                v.kind = Value::Kind::String;
                v.s    = *s;
                return v;
            }
            if (t == "true" || t == "false")
            {
                v.kind = Value::Kind::Bool;
                v.b    = (t == "true");
                return v;
            }
            if (t.front() == '[')
            {
                if (t.back() != ']')
                {
                    err = "unterminated array";
                    return std::nullopt;
                }
                v.kind                 = Value::Kind::Array;
                std::string_view inner = trim(t.substr(1, t.size() - 2));
                std::size_t      pos   = 0;
                while (pos < inner.size())
                {
                    while (pos < inner.size()
                           && (inner[pos] == ' ' || inner[pos] == ','))
                    {
                        ++pos;
                    }
                    if (pos >= inner.size())
                    {
                        break;
                    }
                    if (inner[pos] != '"')
                    {
                        err = "array items must be strings";
                        return std::nullopt;
                    }
                    std::size_t e = pos + 1;
                    while (e < inner.size()
                           && !(inner[e] == '"' && inner[e - 1] != '\\'))
                    {
                        ++e;
                    }
                    if (e >= inner.size())
                    {
                        err = "unterminated string in array";
                        return std::nullopt;
                    }
                    auto s = parse_string(inner.substr(pos, e - pos + 1));
                    if (!s)
                    {
                        err = "bad string in array";
                        return std::nullopt;
                    }
                    v.arr.push_back(*s);
                    pos = e + 1;
                }
                return v;
            }
            std::string num;
            for (char c : t)
            {
                if (c != '_')
                {
                    num += c;
                }
            }
            std::int64_t iv{};
            auto ri = std::from_chars(num.data(), num.data() + num.size(), iv);
            if (ri.ec == std::errc{} && ri.ptr == num.data() + num.size())
            {
                v.kind = Value::Kind::Int;
                v.i    = iv;
                return v;
            }
            double fv{};
            auto rf = std::from_chars(num.data(), num.data() + num.size(), fv);
            if (rf.ec == std::errc{} && rf.ptr == num.data() + num.size())
            {
                v.kind = Value::Kind::Float;
                v.f    = fv;
                return v;
            }
            err = "unrecognized value";
            return std::nullopt;
        }

    }  // namespace detail

    [[nodiscard]] inline ParseResult parse(std::string_view text)
    {
        ParseResult r;
        Config&     c = r.config;
        std::string section;
        std::size_t line_no = 0;

        auto fail = [&](std::string const& m)
        {
            r.errors.push_back(std::format("line {}: {}", line_no, m));
        };

        std::size_t pos = 0;
        while (pos <= text.size())
        {
            std::size_t      nl  = text.find('\n', pos);
            std::string_view raw = text.substr(
                pos,
                nl == std::string_view::npos ? std::string_view::npos : nl - pos
            );
            pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
            ++line_no;
            std::string_view line = detail::trim(detail::strip_comment(raw));
            if (line.empty())
            {
                continue;
            }
            if (line.front() == '[')
            {
                if (line.back() != ']')
                {
                    fail("malformed section header");
                    continue;
                }
                section =
                    std::string(detail::trim(line.substr(1, line.size() - 2)));
                continue;
            }
            auto eq = line.find('=');
            if (eq == std::string_view::npos)
            {
                fail("expected key = value");
                continue;
            }
            std::string key(detail::trim(line.substr(0, eq)));
            std::string err;
            auto        val = detail::parse_value(line.substr(eq + 1), err);
            if (!val)
            {
                fail(std::format("{}: {}", key, err));
                continue;
            }
            std::string full = section.empty() ? key : section + "." + key;

            using K   = detail::Value::Kind;
            auto want = [&](K k, char const* what)
            {
                if (val->kind != k)
                {
                    fail(std::format("{}: expected {}", full, what));
                    return false;
                }
                return true;
            };
            auto set_str = [&](std::string& dst)
            {
                if (want(K::String, "string"))
                {
                    dst = val->s;
                }
            };
            auto set_bool = [&](bool& dst)
            {
                if (want(K::Bool, "bool"))
                {
                    dst = val->b;
                }
            };
            auto set_arr = [&](std::vector<std::string>& dst)
            {
                if (want(K::Array, "array"))
                {
                    dst = val->arr;
                }
            };
            auto set_u32 = [&](std::uint32_t& dst)
            {
                if (!want(K::Int, "integer"))
                {
                    return;
                }
                if (val->i < 0
                    || val->i > std::numeric_limits<std::uint32_t>::max())
                {
                    fail(full + ": out of range");
                    return;
                }
                dst = static_cast<std::uint32_t>(val->i);
            };

            if (full == "server.workers")
            {
                if (val->kind == K::Int)
                {
                    c.workers = std::to_string(val->i);
                }
                else
                {
                    set_str(c.workers);
                }
            }
            else if (full == "server.memoryBudgetMB")
            {
                set_u32(c.memory_budget_mb);
            }
            else if (full == "server.latencyProfile")
            {
                set_str(c.latency_profile);
                if (c.latency_profile != "fast"
                    && c.latency_profile != "balanced"
                    && c.latency_profile != "thorough"
                    && c.latency_profile != "parity")
                {
                    fail(
                        "server.latencyProfile: expected "
                        "fast|balanced|thorough|parity"
                    );
                    c.latency_profile = "balanced";
                }
            }
            else if (full == "language.standard")
            {
                set_str(c.standard);
            }
            else if (full == "language.experimental.cpp29")
            {
                set_arr(c.experimental_cpp29);
            }
            else if (full == "build.provider")
            {
                set_str(c.build_provider);
                if (c.build_provider != "gelly" && c.build_provider != "manual")
                {
                    fail("build.provider: expected gelly|manual");
                    c.build_provider = "gelly";
                }
            }
            else if (full == "build.target")
            {
                set_str(c.build_target);
            }
            else if (full == "build.reuseGellyBmi")
            {
                set_bool(c.reuse_gelly_bmi);
            }
            else if (full == "build.rootModule")
            {
                set_str(c.root_module);
            }
            else if (full == "build.modulePaths")
            {
                set_arr(c.module_paths);
            }
            else if (full == "build.flags")
            {
                set_arr(c.flags);
            }
            else if (full == "constexpr.stepLimit")
            {
                if (want(K::Int, "integer") && val->i >= 0)
                {
                    c.constexpr_step_limit = static_cast<std::uint64_t>(val->i);
                }
            }
            else if (full == "constexpr.timeLimitMs")
            {
                set_u32(c.constexpr_time_ms);
            }
            else if (full == "constexpr.memoryLimitMB")
            {
                set_u32(c.constexpr_memory_mb);
            }
            else if (full == "index.background")
            {
                set_bool(c.index_background);
            }
            else if (full == "index.throttle")
            {
                set_str(c.index_throttle);
            }
            else if (full == "index.location")
            {
                set_str(c.index_location);
            }
            else if (full == "modules.scanner")
            {
                set_str(c.modules_scanner);
                if (c.modules_scanner != "gelly"
                    && c.modules_scanner != "builtin")
                {
                    fail("modules.scanner: expected gelly|builtin");
                    c.modules_scanner = "gelly";
                }
            }
            else if (full == "modules.lsBmi")
            {
                set_bool(c.ls_bmi);
            }
            else if (full == "completion.ml")
            {
                set_bool(c.completion_ml);
            }
            else if (full == "completion.mlBudgetMs")
            {
                set_u32(c.ml_budget_ms);
            }
            else if (full == "diagnostics.collapseInstantiationTrace")
            {
                set_bool(c.collapse_instantiation_trace);
            }
            else if (full == "diagnostics.analyzers")
            {
                set_arr(c.analyzers);
            }
            else if (full == "inlayHints.parameterNames")
            {
                set_bool(c.hint_parameter_names);
            }
            else if (full == "inlayHints.deducedTypes")
            {
                set_bool(c.hint_deduced_types);
            }
            else if (full == "inlayHints.constevalValues")
            {
                set_bool(c.hint_consteval_values);
            }
            else if (full == "inlayHints.reflection")
            {
                set_bool(c.hint_reflection);
            }
            else if (full == "trust.runBuildScripts")
            {
                set_str(c.run_build_scripts);
                if (c.run_build_scripts != "never"
                    && c.run_build_scripts != "ask"
                    && c.run_build_scripts != "always")
                {
                    fail("trust.runBuildScripts: expected never|ask|always");
                    c.run_build_scripts = "ask";
                }
            }
            else
            {
                fail("unknown key " + full);
            }
        }
        return r;
    }

    // Number of analysis worker processes: "auto" => max(2, cores/2) (RFC 5.1).
    [[nodiscard]] inline std::uint32_t resolve_workers(
        Config const& c,
        std::uint32_t cores
    )
    {
        if (c.workers == "auto")
        {
            return std::clamp(cores / 2, 1u, 2u);
        }
        std::uint32_t n = 0;
        auto          r = std::from_chars(
            c.workers.data(),
            c.workers.data() + c.workers.size(),
            n
        );
        if (r.ec != std::errc{} || n == 0)
        {
            return std::clamp(cores / 2, 1u, 2u);
        }
        return n;
    }

}  // namespace cppls::config
