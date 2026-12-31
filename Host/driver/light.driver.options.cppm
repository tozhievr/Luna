export module light.driver.options;


import std;
export import light.ast;
export import light.lexer.rules;
export import light.parser;
export import light.sema;
export import light.cg;
export import light.driver.lower;
export import light.driver.config;
export import light.driver.i18n;
export import light.driver.plugins;

export namespace light::driver
{
    namespace ast         = light::ast;
    namespace stream      = light::ast::stream;
    namespace parser      = light::parser;
    namespace sema        = light::sema;
    namespace cg          = light::codegen;
    namespace diagnostics = light::diagnostics;

    enum class EmitKind : std::uint8_t
    {
        Executable,
        Object,
        Asm,
        Mir,
        Bitcode,
        Flat,
        JitRun,
        CheckOnly,
        DepScan,
        Bmi,
        Wasm,
    };

    enum class InputKind : std::uint8_t
    {
        Auto,
        Cpp,
        Mir,
        Bitcode,
    };

    enum class ColorMode : std::uint8_t
    {
        Auto,
        Always,
        Never,
    };

    struct InputUnit
    {
        std::string name;
        InputKind   kind = InputKind::Auto;
        std::string source_text;  // if non-empty, used instead of reading disk
        std::vector<std::uint8_t> binary_bytes;  // for in-memory .lmir bitcode
    };

    struct DriverHooks
    {
        std::function<void(std::string_view)>                    on_unit_start;
        std::function<void(std::string_view, bool)>              on_unit_done;
        std::function<void(diagnostics::DiagnosticEvent const&)> on_diagnostic;
    };

    struct DriverOptions
    {
        std::vector<InputUnit>     inputs;
        std::string                output_path;
        EmitKind                   emit        = EmitKind::Executable;
        BuildProfile               profile     = BuildProfile::Custom;
        TargetPlatform             platform    = TargetPlatform::Win11;
        StdlibMode                 stdlib_mode = StdlibMode::Auto;
        std::string                stdlib_dir;
        DiagFormat                 diag_format = DiagFormat::Text;
        cg::OptLevel               opt_level   = cg::OptLevel::O2;
        cg::TargetOS               os          = cg::TargetOS::Windows;
        cg::ObjFormat              obj_format  = cg::ObjFormat::Default;
        cg::x64::CpuTarget         cpu         = cg::x64::CpuTarget::Generic;
        PassConfig                 passes{};
        ast::LanguageProfile       language_profile{};
        // Opt-in editor limit, applied after resolving transitive imports.
        std::size_t                analysis_source_limit = 0;
        bool                       enable_lto          = false;
        bool                       use_sysv_abi        = false;
        bool                       no_red_zone         = false;
        bool                       internalize         = true;
        bool                       whole_program_dce   = true;
        bool                       deterministic_build = true;
        bool                       warnings_as_errors  = false;
        bool                       suppress_warnings   = false;
        std::size_t                max_errors          = 0;  // 0 = unlimited
        std::vector<std::string>   export_roots;
        std::string                entry = "main";
        std::string                vela_package = "dev.local.app";
        std::string                vela_publisher = std::string(64, '0');
        unsigned                   vela_page = 4096;
        std::vector<std::string>   libraries;
        std::vector<std::string>   dlls;
        std::string                dll_directory;
        std::vector<std::string>   module_search_paths;
        std::vector<ModuleMapping> module_mappings;
        std::vector<std::pair<std::string, std::string>> defines;
        bool                                             bmi_thin = false;
        bool                                             ray_exports = false;
        std::string                                      depfile_path;
        std::string                                      time_trace_path;
        std::string                                      plugin_dir;
        bool                                             enable_lint = false;
        std::string   lint_config;  // lint.toml; empty = search upward from the
                                    // first input
        bool          flat_include_bss = false;
        std::uint64_t image_base       = 0;
        bool          gui_subsystem    = false;
        bool          verify_ir        = true;
        bool          dump_ir          = false;
        bool          dump_asm         = false;
        bool          time_passes      = false;
        bool          verbose          = false;
        ColorMode     color            = ColorMode::Auto;
        cg::DiagLanguage   language    = cg::DiagLanguage::English;
        cg::JitHost const* jit_host    = nullptr;
        std::ostream*      diag_stream = &std::cerr;
        DriverHooks        hooks{};
    };

    struct PhaseTimings
    {
        double frontend_ms = 0.0;
        double lower_ms    = 0.0;
        double opt_lto_ms  = 0.0;
        double codegen_ms  = 0.0;
        double jit_run_ms  = 0.0;
        double total_ms    = 0.0;
    };

    struct DriverResult
    {
        bool analysis_deferred = false;
        bool                                      ok             = false;
        int                                       jit_exit_code  = 0;
        std::size_t                               error_count    = 0;
        std::size_t                               warning_count  = 0;
        std::size_t                               units_compiled = 0;
        std::size_t                               code_size      = 0;
        std::uint64_t                             cache_key      = 0;
        std::uint64_t                             output_hash    = 0;
        LoweringStats                             lowering{};
        PhaseTimings                              timings{};
        cg::ByteBuffer                            output_bytes;
        std::string                               mir_dump;
        std::string                               asm_dump;
        std::string                               dep_scan_json;
        std::vector<ModuleDepInfo>                dep_infos;
        std::vector<plugins::LintFinding>         lint_findings;
        bool                                      i18n_plugin_loaded = false;
        bool                                      lint_plugin_loaded = false;
        std::vector<std::string>                  json_diagnostics;
        std::vector<diagnostics::DiagnosticEvent> diagnostics_log;
    };

    [[nodiscard]] inline std::optional<cg::x64::CpuTarget> parse_cpu_target(
        std::string_view name
    ) noexcept
    {
        if (name == "generic" || name == "x86-64" || name == "skylake"
            || name == "skl")
        {
            return cg::x64::CpuTarget::Skylake;
        }
        if (name == "icelake" || name == "icl")
        {
            return cg::x64::CpuTarget::IceLake;
        }
        if (name == "alderlake" || name == "adl" || name == "adl-p")
        {
            return cg::x64::CpuTarget::AlderLake;
        }
        if (name == "zen3")
        {
            return cg::x64::CpuTarget::Zen3;
        }
        if (name == "zen4")
        {
            return cg::x64::CpuTarget::Zen4;
        }
        if (name == "zen5")
        {
            return cg::x64::CpuTarget::Zen5;
        }
        return std::nullopt;
    }

    [[nodiscard]] constexpr std::string_view emit_kind_name(EmitKind k) noexcept
    {
        switch (k)
        {
            case EmitKind::Executable:
                return "exe";
            case EmitKind::Object:
                return "obj";
            case EmitKind::Asm:
                return "asm";
            case EmitKind::Mir:
                return "mir";
            case EmitKind::Bitcode:
                return "lmir";
            case EmitKind::Wasm:
                return "wasm";
            case EmitKind::Flat:
                return "flat";
            case EmitKind::JitRun:
                return "jit";
            case EmitKind::CheckOnly:
                return "check";
            case EmitKind::DepScan:
                return "deps";
            case EmitKind::Bmi:
                return "bmi";
        }
        return "unknown";
    }

    inline void apply_profile(
        DriverOptions& opts,
        BuildProfile   profile
    ) noexcept
    {
        opts.profile = profile;
        switch (profile)
        {
            case BuildProfile::Custom:
                break;
            case BuildProfile::Debug:
                opts.opt_level                   = cg::OptLevel::O0;
                opts.enable_lto                  = false;
                opts.verify_ir                   = true;
                opts.passes.enable_inlining      = false;
                opts.passes.enable_slp_vectorize = false;
                break;
            case BuildProfile::Release:
                opts.opt_level                   = cg::OptLevel::O2;
                opts.enable_lto                  = true;
                opts.whole_program_dce           = true;
                opts.passes.enable_inlining      = true;
                opts.passes.enable_slp_vectorize = true;
                break;
            case BuildProfile::ReleaseMax:
                opts.opt_level               = cg::OptLevel::O3;
                opts.enable_lto              = true;
                opts.internalize             = true;
                opts.whole_program_dce       = true;
                opts.passes.inline_threshold = 450;
                break;
            case BuildProfile::Size:
                opts.opt_level               = cg::OptLevel::O2;
                opts.enable_lto              = true;
                opts.whole_program_dce       = true;
                opts.passes.inline_threshold = 75;
                break;
            case BuildProfile::Win11Native:
                opts.platform    = TargetPlatform::Win11;
                opts.os          = cg::TargetOS::Windows;
                opts.obj_format  = cg::ObjFormat::Coff;
                opts.stdlib_mode = StdlibMode::Win11;
                opts.opt_level   = cg::OptLevel::O2;
                break;
            case BuildProfile::NextOSKernel:
                opts.platform     = TargetPlatform::NextOS;
                opts.os           = cg::TargetOS::Baremetal;
                opts.obj_format   = cg::ObjFormat::Elf64;
                opts.stdlib_mode  = StdlibMode::NextOS;
                opts.opt_level    = cg::OptLevel::O2;
                opts.enable_lto   = true;
                opts.use_sysv_abi = true;
                opts.no_red_zone  = true;
                break;
        }
    }

    [[nodiscard]] inline std::uint64_t compute_cache_key(
        DriverOptions const& opts
    ) noexcept
    {
        std::uint64_t h   = fnv1a_64("lunac-npabi-v1");
        auto          mix = [&](std::string_view s) noexcept
        {
            h = fnv1a_64(s, h ^ 0x9e37'79b9'7f4a'7c15ull);
        };
        mix(emit_kind_name(opts.emit));
        if (opts.emit == EmitKind::Bmi) mix(opts.bmi_thin ? "lbmi3-thin" : "lbmi3");
        mix(target_platform_name(opts.platform));
        mix(stdlib_mode_name(opts.stdlib_mode));
        if (!opts.stdlib_dir.empty())
        {
            mix(opts.stdlib_dir);
        }
        mix(opts.language_profile.version == ast::LanguageVersion::Cpp29Draft
                ? "std29"
                : "std26");
        mix(hex64(opts.language_profile.features));
        mix(std::to_string(static_cast<unsigned>(opts.opt_level)));
        mix(std::to_string(static_cast<unsigned>(opts.cpu)));
        mix(opts.enable_lto ? "lto1" : "lto0");
        mix(opts.internalize ? "int1" : "int0");
        mix(opts.whole_program_dce ? "dce1" : "dce0");
        mix(opts.entry);
        if (opts.platform == TargetPlatform::NextOS)
        {
            mix(opts.vela_package);
            mix(opts.vela_publisher);
            mix(std::to_string(opts.vela_page));
        }
        mix(hex64(opts.image_base));
        mix(opts.flat_include_bss ? "bss1" : "bss0");
        for (auto const& [k, v] : opts.defines)
        {
            mix(k);
            mix(v);
        }
        for (auto const& mm : opts.module_mappings)
        {
            mix(mm.module_name);
            mix(mm.bmi_path);
        }
        for (auto const& u : opts.inputs)
        {
            mix(u.name);
            if (!u.source_text.empty())
            {
                mix(hex64(fnv1a_64(u.source_text)));
            }
            else if (!u.binary_bytes.empty())
            {
                mix(hex64(fnv1a_64_bytes(u.binary_bytes)));
            }
        }
        return h;
    }

    inline bool apply_config_kv(
        DriverOptions&                                          opts,
        std::vector<std::pair<std::string, std::string>> const& kv
    )
    {
        for (auto const& [k, v] : kv)
        {
            if (k == "profile")
            {
                if (auto p = parse_build_profile(v))
                {
                    apply_profile(opts, *p);
                }
                else
                {
                    return false;
                }
            }
            else if (k == "platform" || k == "target")
            {
                if (auto tp = parse_target_platform(v))
                {
                    opts.platform = *tp;
                    opts.os       = (*tp == TargetPlatform::Win11)
                                        ? cg::TargetOS::Windows
                                    : (*tp == TargetPlatform::Linux)
                                        ? cg::TargetOS::Linux
                                        : cg::TargetOS::Baremetal;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "stdlib")
            {
                if (auto sm = parse_stdlib_mode(v))
                {
                    opts.stdlib_mode = *sm;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "opt" || k == "opt_level")
            {
                if (v == "0" || v == "O0")
                {
                    opts.opt_level = cg::OptLevel::O0;
                }
                else if (v == "1" || v == "O1")
                {
                    opts.opt_level = cg::OptLevel::O1;
                }
                else if (v == "2" || v == "O2")
                {
                    opts.opt_level = cg::OptLevel::O2;
                }
                else if (v == "3" || v == "O3")
                {
                    opts.opt_level = cg::OptLevel::O3;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "cpu")
            {
                if (auto c = parse_cpu_target(v))
                {
                    opts.cpu = *c;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "lto")
            {
                opts.enable_lto = (v == "true" || v == "1" || v == "on");
            }
            else if (k == "werror")
            {
                opts.warnings_as_errors =
                    (v == "true" || v == "1" || v == "on");
            }
            else if (k == "diag_format")
            {
                if (auto df = parse_diag_format(v))
                {
                    opts.diag_format = *df;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "entry")
            {
                opts.entry = v;
            }
            else if (k == "module_path")
            {
                opts.module_search_paths.push_back(v);
            }
            else if (k == "define")
            {
                auto eq = v.find('=');
                if (eq == std::string::npos)
                {
                    opts.defines.emplace_back(v, "1");
                }
                else
                {
                    opts.defines.emplace_back(
                        v.substr(0, eq),
                        v.substr(eq + 1)
                    );
                }
            }
            else if (k == "std")
            {
                if (v == "26" || v == "c++26")
                {
                    opts.language_profile.version = ast::LanguageVersion::Cpp26;
                }
                else if (v == "29" || v == "c++29" || v == "c++2d")
                {
                    opts.language_profile.version =
                        ast::LanguageVersion::Cpp29Draft;
                }
                else
                {
                    return false;
                }
            }
            else if (k == "experimental")
            {
                if (v == "true" || v == "1" || v == "on")
                {
                    opts.language_profile.features = (1ull << 14) - 1;
                }
                else
                {
                    opts.language_profile.features = 0;
                }
            }
        }
        return true;
    }

    // Whole-declaration Earley regions grow with the declaration: a 2000-entry
    // constexpr table needs far more states than the defaults allow. Hitting a
    // budget used to escape as an exception and terminate the process (and the
    // language server with it).
    [[nodiscard]] inline parser::generalized::ChartLimits
    large_chart_limits() noexcept
    {
        parser::generalized::ChartLimits c;
        c.positions             = 1u << 20;
        c.states                = 120'000'000;
        c.column_states         = 8'000'000;
        c.forest_nodes          = 60'000'000;
        c.alternatives          = 90'000'000;
        c.alternatives_per_node = 1u << 17;
        c.conditions            = 1u << 20;
        c.steps                 = 8'000'000'000ull;
        return c;
    }

    [[nodiscard]] inline parser::generalized::EvidenceLimits
    large_evidence_limits() noexcept
    {
        parser::generalized::EvidenceLimits e;
        e.variables   = 40'000'000;
        e.edges       = 160'000'000;
        e.arity       = 1u << 20;
        e.evaluations = 800'000'000;
        e.reads       = 6'400'000'000ull;
        return e;
    }
}  // namespace light::driver
