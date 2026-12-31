export module light.driver.gelly;

import std;
import light.cg;
import light.driver;

export namespace light::driver::gelly
{

    namespace cg = light::codegen;

    inline constexpr std::string_view kProtocolVersion = "gelly-lunac-v1";

    // ─── Capabilities Manifest for Gelly ────────────────────────────────────

    [[nodiscard]] inline std::string capabilities_json()
    {
        std::string cpus;
        for (std::size_t i = 0; i < cg::x64::archdb_cpu_count; ++i)
        {
            if (i > 0)
            {
                cpus += ",";
            }
            cpus += std::format("\"{}\"", cg::x64::cpu_profiles[i].name);
        }
        return std::format(
            "{{\"protocol\":\"{}\",\"compiler\":\"lunac\",\"version\":\"1.0."
            "0\","
            "\"abi\":\"npabi\","
            "\"targets\":[\"win11\",\"nextos\",\"linux\",\"baremetal\"],"
            "\"stdlib_variants\":[\"win11\",\"nextos\",\"core\",\"none\"],"
            "\"profiles\":[\"debug\",\"release\",\"release-max\",\"size\","
            "\"win11-native\",\"nextos-kernel\"],"
            "\"emits\":[\"exe\",\"obj\",\"asm\",\"mir\",\"lmir\",\"bmi\","
            "\"flat\",\"wasm\",\"jit\",\"check\",\"deps\"],"
            "\"cpus\":[{}],"
            "\"features\":[\"persistent_daemon\",\"ndjson_rpc\",\"module_dep_"
            "scan\","
            "\"parallel_wave_planner\",\"in_memory_artifact_cache\",\"content_"
            "addressed_keys\","
            "\"structured_diagnostics\",\"chrome_time_trace\"]}}",
            kProtocolVersion,
            cpus
        );
    }

    // ─── Parallel Wave Module Graph Planner (for Gelly Parallel Builds) ─────

    struct ModuleBuildPlan
    {
        bool ok        = true;
        bool has_cycle = false;
        std::vector<std::vector<std::string>>
            waves;  // parallel build waves (source paths)
        std::vector<std::string>
            cycle_nodes;  // unresolved nodes if cycle exists
        std::vector<ModuleDepInfo> units;
    };

    [[nodiscard]] inline ModuleBuildPlan plan_module_graph(
        std::vector<ModuleDepInfo> const& deps
    )
    {
        ModuleBuildPlan plan{};
        plan.units = deps;

        // Map provided module name -> unit index
        std::unordered_map<std::string, std::size_t> provider;
        for (std::size_t i = 0; i < deps.size(); ++i)
        {
            if (!deps[i].provides.empty())
            {
                provider[deps[i].provides] = i;
            }
        }

        std::size_t const                     n = deps.size();
        std::vector<std::vector<std::size_t>> adj(n);
        std::vector<std::size_t>              indegree(n, 0);

        for (std::size_t i = 0; i < n; ++i)
        {
            for (auto const& imp : deps[i].imports)
            {
                if (auto it = provider.find(imp);
                    it != provider.end() && it->second != i)
                {
                    adj[it->second].push_back(i);
                    ++indegree[i];
                }
            }
        }

        // Kahn's algorithm grouped into parallel execution waves.
        std::vector<std::size_t> frontier;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (indegree[i] == 0)
            {
                frontier.push_back(i);
            }
        }

        std::size_t visited = 0;
        while (!frontier.empty())
        {
            std::vector<std::string> wave_paths;
            wave_paths.reserve(frontier.size());
            std::vector<std::size_t> next_frontier;

            for (std::size_t u : frontier)
            {
                wave_paths.push_back(deps[u].source_path);
                ++visited;
                for (std::size_t v : adj[u])
                {
                    if (--indegree[v] == 0)
                    {
                        next_frontier.push_back(v);
                    }
                }
            }
            plan.waves.push_back(std::move(wave_paths));
            frontier = std::move(next_frontier);
        }

        if (visited < n)
        {
            plan.ok        = false;
            plan.has_cycle = true;
            for (std::size_t i = 0; i < n; ++i)
            {
                if (indegree[i] > 0)
                {
                    plan.cycle_nodes.push_back(
                        deps[i].provides.empty() ? deps[i].source_path
                                                 : deps[i].provides
                    );
                }
            }
        }

        return plan;
    }

    [[nodiscard]] inline std::string format_module_plan_json(
        ModuleBuildPlan const& plan
    )
    {
        std::string out = std::format(
            "{{\"ok\":{},\"has_cycle\":{},\"waves\":[",
            plan.ok ? "true" : "false",
            plan.has_cycle ? "true" : "false"
        );
        for (std::size_t w = 0; w < plan.waves.size(); ++w)
        {
            if (w > 0)
            {
                out += ",";
            }
            out += "[";
            for (std::size_t i = 0; i < plan.waves[w].size(); ++i)
            {
                if (i > 0)
                {
                    out += ",";
                }
                out += std::format("\"{}\"", json_escape(plan.waves[w][i]));
            }
            out += "]";
        }
        out += "],\"cycle_nodes\":[";
        for (std::size_t i = 0; i < plan.cycle_nodes.size(); ++i)
        {
            if (i > 0)
            {
                out += ",";
            }
            out += std::format("\"{}\"", json_escape(plan.cycle_nodes[i]));
        }
        out += "]}";
        return out;
    }

    // ─── Minimal Zero-Dependency JSON Field Extractors for NDJSON RPC ───────

    namespace detail
    {

        [[nodiscard]] inline std::optional<std::string> extract_json_string(
            std::string_view json,
            std::string_view key
        )
        {
            std::string needle = std::format("\"{}\"", key);
            std::size_t pos    = json.find(needle);
            if (pos == std::string_view::npos)
            {
                return std::nullopt;
            }
            pos += needle.size();
            while (
                pos < json.size()
                && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':'))
            {
                ++pos;
            }
            if (pos >= json.size() || json[pos] != '"')
            {
                return std::nullopt;
            }
            ++pos;
            std::string out;
            while (pos < json.size() && json[pos] != '"')
            {
                if (json[pos] == '\\' && pos + 1 < json.size())
                {
                    char esc = json[pos + 1];
                    switch (esc)
                    {
                        case 'n':
                            out.push_back('\n');
                            break;
                        case 'r':
                            out.push_back('\r');
                            break;
                        case 't':
                            out.push_back('\t');
                            break;
                        case '"':
                            out.push_back('"');
                            break;
                        case '\\':
                            out.push_back('\\');
                            break;
                        default:
                            out.push_back(esc);
                            break;
                    }
                    pos += 2;
                }
                else
                {
                    out.push_back(json[pos++]);
                }
            }
            return out;
        }

        [[nodiscard]] inline std::optional<bool> extract_json_bool(
            std::string_view json,
            std::string_view key
        )
        {
            std::string needle = std::format("\"{}\"", key);
            std::size_t pos    = json.find(needle);
            if (pos == std::string_view::npos)
            {
                return std::nullopt;
            }
            pos += needle.size();
            while (
                pos < json.size()
                && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == ':'))
            {
                ++pos;
            }
            if (json.substr(pos).starts_with("true"))
            {
                return true;
            }
            if (json.substr(pos).starts_with("false"))
            {
                return false;
            }
            return std::nullopt;
        }

        [[nodiscard]] inline std::vector<std::string> extract_json_string_array(
            std::string_view json,
            std::string_view key
        )
        {
            std::vector<std::string> result;
            std::string              needle = std::format("\"{}\"", key);
            std::size_t              pos    = json.find(needle);
            if (pos == std::string_view::npos)
            {
                return result;
            }
            pos += needle.size();
            while (pos < json.size() && json[pos] != '[')
            {
                ++pos;
            }
            if (pos >= json.size())
            {
                return result;
            }
            ++pos;
            while (pos < json.size() && json[pos] != ']')
            {
                while (pos < json.size()
                       && (json[pos] == ' ' || json[pos] == ','
                           || json[pos] == '\t'))
                {
                    ++pos;
                }
                if (pos >= json.size() || json[pos] == ']')
                {
                    break;
                }
                if (json[pos] == '"')
                {
                    ++pos;
                    std::string item;
                    while (pos < json.size() && json[pos] != '"')
                    {
                        if (json[pos] == '\\' && pos + 1 < json.size())
                        {
                            char esc = json[pos + 1];
                            if (esc == 'n')
                            {
                                item.push_back('\n');
                            }
                            else if (esc == 'r')
                            {
                                item.push_back('\r');
                            }
                            else if (esc == 't')
                            {
                                item.push_back('\t');
                            }
                            else
                            {
                                item.push_back(esc);
                            }
                            pos += 2;
                        }
                        else
                        {
                            item.push_back(json[pos++]);
                        }
                    }
                    if (pos < json.size())
                    {
                        ++pos;
                    }
                    result.push_back(std::move(item));
                }
                else
                {
                    ++pos;
                }
            }
            return result;
        }

    }  // namespace detail

    // ─── Persistent Gelly Build Session (In-Memory Cache + NDJSON Daemon) ───

    struct GellySessionStats
    {
        std::uint64_t requests_served    = 0;
        std::uint64_t scan_cache_hits    = 0;
        std::uint64_t compile_cache_hits = 0;
        std::size_t   cached_scans       = 0;
        std::size_t   cached_artifacts   = 0;
    };

    struct CachedArtifact
    {
        std::uint64_t             cache_key   = 0;
        std::uint64_t             output_hash = 0;
        std::size_t               code_size   = 0;
        int                       jit_exit    = 0;
        std::vector<std::uint8_t> bytes;
    };

    class GellySession final
    {
        CompilerDriver                                    driver_{};
        std::unordered_map<std::string, ModuleDepInfo>    scan_cache_;
        std::unordered_map<std::uint64_t, CachedArtifact> compile_cache_;
        std::uint64_t                                     requests_served_ = 0;
        std::uint64_t                                     scan_cache_hits_ = 0;
        std::uint64_t compile_cache_hits_                                  = 0;
        bool          should_exit_ = false;

      public:

        GellySession() = default;

        [[nodiscard]] bool should_exit() const noexcept
        {
            return should_exit_;
        }

        [[nodiscard]] GellySessionStats stats() const noexcept
        {
            return GellySessionStats{
                .requests_served    = requests_served_,
                .scan_cache_hits    = scan_cache_hits_,
                .compile_cache_hits = compile_cache_hits_,
                .cached_scans       = scan_cache_.size(),
                .cached_artifacts   = compile_cache_.size(),
            };
        }

        void invalidate(std::string_view path = {})
        {
            if (path.empty())
            {
                scan_cache_.clear();
                compile_cache_.clear();
                return;
            }
            scan_cache_.erase(std::string(path));
            compile_cache_.clear();
        }

        [[nodiscard]] ModuleDepInfo scan_unit(
            std::string_view path,
            std::string_view inline_src = {}
        )
        {
            std::string text(inline_src);
            if (text.empty())
            {
                (void)light::driver::detail::read_file_text(path, text);
            }
            std::uint64_t h = fnv1a_64(text);
            if (auto it = scan_cache_.find(std::string(path));
                it != scan_cache_.end() && it->second.content_hash == h)
            {
                ++scan_cache_hits_;
                return it->second;
            }
            ModuleDepInfo info             = scan_module_deps(path, text);
            scan_cache_[std::string(path)] = info;
            return info;
        }

        [[nodiscard]] std::string handle_request_json(std::string_view req)
        {
            ++requests_served_;
            std::string id =
                detail::extract_json_string(req, "id").value_or("0");
            std::string op =
                detail::extract_json_string(req, "op").value_or("");

            if (op == "handshake" || op == "capabilities")
            {
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":true,\"capabilities\":{}}}",
                    json_escape(id),
                    capabilities_json()
                );
            }

            if (op == "shutdown")
            {
                should_exit_ = true;
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":true,\"status\":\"shutting_down\"}"
                    "}",
                    json_escape(id)
                );
            }

            if (op == "invalidate")
            {
                auto path =
                    detail::extract_json_string(req, "path").value_or("");
                invalidate(path);
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":true,\"invalidated\":\"{}\"}}",
                    json_escape(id),
                    json_escape(path)
                );
            }

            if (op == "stats")
            {
                auto st = stats();
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":true,\"requests_served\":{},\"scan_"
                    "cache_hits\":{},"
                    "\"compile_cache_hits\":{},\"cached_scans\":{},\"cached_"
                    "artifacts\":{}}}",
                    json_escape(id),
                    st.requests_served,
                    st.scan_cache_hits,
                    st.compile_cache_hits,
                    st.cached_scans,
                    st.cached_artifacts
                );
            }

            if (op == "scan_deps")
            {
                auto path = detail::extract_json_string(req, "path")
                                .value_or("<inline>");
                auto src =
                    detail::extract_json_string(req, "source").value_or("");
                std::uint64_t              hits_before = scan_cache_hits_;
                ModuleDepInfo              info        = scan_unit(path, src);
                bool                       hit = scan_cache_hits_ > hits_before;
                std::vector<ModuleDepInfo> one{info};
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":true,\"cache_hit\":{},\"deps\":{}}"
                    "}",
                    json_escape(id),
                    hit ? "true" : "false",
                    format_dep_scan_json(one)
                );
            }

            if (op == "plan_graph")
            {
                auto paths = detail::extract_json_string_array(req, "paths");
                auto sources =
                    detail::extract_json_string_array(req, "sources");
                std::vector<ModuleDepInfo> deps;
                deps.reserve(paths.size());
                for (std::size_t i = 0; i < paths.size(); ++i)
                {
                    std::string_view src = (i < sources.size())
                                               ? std::string_view(sources[i])
                                               : std::string_view{};
                    deps.push_back(scan_unit(paths[i], src));
                }
                auto plan = plan_module_graph(deps);
                return std::format(
                    "{{\"id\":\"{}\",\"ok\":{},\"plan\":{}}}",
                    json_escape(id),
                    plan.ok ? "true" : "false",
                    format_module_plan_json(plan)
                );
            }

            if (op == "compile")
            {
                DriverOptions opts{};
                opts.diag_stream = nullptr;
                opts.diag_format = DiagFormat::Gelly;

                if (auto prof = detail::extract_json_string(req, "profile"))
                {
                    if (auto p = parse_build_profile(*prof))
                    {
                        apply_profile(opts, *p);
                    }
                }
                if (auto tgt = detail::extract_json_string(req, "target"))
                {
                    if (auto tp = parse_target_platform(*tgt))
                    {
                        opts.platform = *tp;
                        opts.os       = (*tp == TargetPlatform::Win11)
                                            ? cg::TargetOS::Windows
                                        : (*tp == TargetPlatform::Linux)
                                            ? cg::TargetOS::Linux
                                            : cg::TargetOS::Baremetal;
                    }
                }
                if (auto stdlib = detail::extract_json_string(req, "stdlib"))
                {
                    if (auto sm = parse_stdlib_mode(*stdlib))
                    {
                        opts.stdlib_mode = *sm;
                    }
                }
                if (auto opt = detail::extract_json_string(req, "opt"))
                {
                    if (*opt == "O0" || *opt == "0")
                    {
                        opts.opt_level = cg::OptLevel::O0;
                    }
                    else if (*opt == "O1" || *opt == "1")
                    {
                        opts.opt_level = cg::OptLevel::O1;
                    }
                    else if (*opt == "O2" || *opt == "2")
                    {
                        opts.opt_level = cg::OptLevel::O2;
                    }
                    else if (*opt == "O3" || *opt == "3")
                    {
                        opts.opt_level = cg::OptLevel::O3;
                    }
                }
                if (auto cpu = detail::extract_json_string(req, "cpu"))
                {
                    if (auto c = parse_cpu_target(*cpu))
                    {
                        opts.cpu = *c;
                    }
                }
                if (auto lto = detail::extract_json_bool(req, "lto"))
                {
                    opts.enable_lto = *lto;
                }
                if (auto emit = detail::extract_json_string(req, "emit"))
                {
                    if (*emit == "exe")
                    {
                        opts.emit = EmitKind::Executable;
                    }
                    else if (*emit == "obj")
                    {
                        opts.emit = EmitKind::Object;
                    }
                    else if (*emit == "asm")
                    {
                        opts.emit = EmitKind::Asm;
                    }
                    else if (*emit == "mir")
                    {
                        opts.emit = EmitKind::Mir;
                    }
                    else if (*emit == "lmir")
                    {
                        opts.emit = EmitKind::Bitcode;
                    }
                    else if (*emit == "bmi")
                    {
                        opts.emit = EmitKind::Bmi;
                    }
                    else if (*emit == "wasm")
                    {
                        opts.emit = EmitKind::Wasm;
                    }
                    else if (*emit == "flat")
                    {
                        opts.emit = EmitKind::Flat;
                    }
                    else if (*emit == "jit")
                    {
                        opts.emit = EmitKind::JitRun;
                    }
                    else if (*emit == "check")
                    {
                        opts.emit = EmitKind::CheckOnly;
                    }
                    else if (*emit == "deps")
                    {
                        opts.emit = EmitKind::DepScan;
                    }
                }
                if (auto out = detail::extract_json_string(req, "output"))
                {
                    opts.output_path = *out;
                }

                InputUnit u{};
                u.name = detail::extract_json_string(req, "path")
                             .value_or("<gelly-unit>");
                u.source_text =
                    detail::extract_json_string(req, "source").value_or("");
                if (u.source_text.empty() && !u.name.starts_with("<"))
                {
                    (void)light::driver::detail::read_file_text(
                        u.name,
                        u.source_text
                    );
                }
                opts.inputs.push_back(std::move(u));

                std::uint64_t key = compute_cache_key(opts);
                if (opts.emit != EmitKind::JitRun)
                {
                    if (auto it = compile_cache_.find(key);
                        it != compile_cache_.end())
                    {
                        ++compile_cache_hits_;
                        if (!opts.output_path.empty()
                            && !it->second.bytes.empty())
                        {
                            (void)light::driver::detail::write_file_bytes(
                                opts.output_path,
                                it->second.bytes
                            );
                        }
                        return std::format(
                            "{{\"id\":\"{}\",\"ok\":true,\"cache_hit\":true,"
                            "\"cache_key\":\"{}\","
                            "\"output_hash\":\"{}\",\"code_size\":{},"
                            "\"diagnostics\":[]}}",
                            json_escape(id),
                            hex64(key),
                            hex64(it->second.output_hash),
                            it->second.code_size
                        );
                    }
                }

                DriverResult res = driver_.run(opts);
                if (res.ok && opts.emit != EmitKind::JitRun)
                {
                    CachedArtifact art{};
                    art.cache_key   = key;
                    art.output_hash = res.output_hash;
                    art.code_size   = res.code_size;
                    art.jit_exit    = res.jit_exit_code;
                    auto view       = res.output_bytes.view();
                    art.bytes.assign(view.begin(), view.end());
                    compile_cache_[key] = std::move(art);
                }

                std::string diags = "[";
                for (std::size_t i = 0; i < res.json_diagnostics.size(); ++i)
                {
                    if (i > 0)
                    {
                        diags += ",";
                    }
                    diags += res.json_diagnostics[i];
                }
                diags += "]";

                return std::format(
                    "{{\"id\":\"{}\",\"ok\":{},\"cache_hit\":false,\"cache_"
                    "key\":\"{}\","
                    "\"output_hash\":\"{}\",\"code_size\":{},\"jit_exit_code\":"
                    "{},"
                    "\"timings\":{{\"frontend_ms\":{:.3f},\"lower_ms\":{:.3f},"
                    "\"opt_lto_ms\":{:.3f},\"codegen_ms\":{:.3f},\"total_ms\":{"
                    ":.3f}}},"
                    "\"diagnostics\":{}}}",
                    json_escape(id),
                    res.ok ? "true" : "false",
                    hex64(res.cache_key),
                    hex64(res.output_hash),
                    res.code_size,
                    res.jit_exit_code,
                    res.timings.frontend_ms,
                    res.timings.lower_ms,
                    res.timings.opt_lto_ms,
                    res.timings.codegen_ms,
                    res.timings.total_ms,
                    diags
                );
            }

            return std::format(
                "{{\"id\":\"{}\",\"ok\":false,\"error\":\"unknown op '{}'\"}}",
                json_escape(id),
                json_escape(op)
            );
        }

        int run_stdio_daemon(std::istream& in, std::ostream& out)
        {
            std::string line;
            while (!should_exit_ && std::getline(in, line))
            {
                if (line.empty())
                {
                    continue;
                }
                std::string resp = handle_request_json(line);
                out << resp << "\n" << std::flush;
            }
            return 0;
        }
    };

}  // namespace light::driver::gelly
