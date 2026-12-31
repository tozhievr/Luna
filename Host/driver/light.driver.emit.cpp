module light.driver;
import std;
import light.cg.wasm;
import light.driver.elf;
import light.driver.vela;

namespace light::driver
{
    bool CompilerDriver::generate_output(
        DriverOptions const&                      opts,
        DriverResult&                             result,
        std::vector<std::unique_ptr<cg::Module>>& lowered_modules,
        cg::Diag&                                 global_diag,
        ExecutionPhaseTracker*                    tracker
    )
    {
        auto set_phase = [&](std::string_view phase, std::string_view file = {})
        {
            if (tracker == nullptr)
            {
                return;
            }
            tracker->phase = std::string(phase);
            if (!file.empty())
            {
                tracker->file = std::string(file);
            }
        };
        using Clock   = std::chrono::steady_clock;
        auto ms_since = [](Clock::time_point a, Clock::time_point b)
        {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };

        auto const t_opt0           = Clock::now();
        bool const is_whole_program = opts.emit == EmitKind::Executable
                                      || opts.emit == EmitKind::Flat
                                      || opts.emit == EmitKind::JitRun;
        bool const use_lto = opts.enable_lto || lowered_modules.size() > 1
                             || (is_whole_program && opts.whole_program_dce);
        std::unique_ptr<cg::Module> final_mod;

        if (use_lto)
        {
            cg::LtoSession session;
            for (std::size_t i = 0; i < lowered_modules.size(); ++i)
            {
                session.submit_unit(
                    static_cast<std::uint64_t>(i + 1),
                    std::move(lowered_modules[i]),
                    1
                );
            }
            if (!opts.entry.empty())
            {
                session.add_export_root(opts.entry);
            }
            for (auto const& root : opts.export_roots)
            {
                session.add_export_root(root);
            }
            for (auto const& exp : result.lowering.dllexport_symbols)
            {
                session.add_export_root(exp);
            }
            cg::LtoOptions lto_opts{};
            lto_opts.opt_level = opts.opt_level;
            lto_opts.cpu       = opts.cpu;
            lto_opts.internalize =
                opts.emit != EmitKind::Wasm && opts.internalize;
            lto_opts.whole_program_dce =
                opts.emit != EmitKind::Wasm && opts.whole_program_dce;
            lto_opts.strip_dead_data = opts.platform == TargetPlatform::NextOS
                                       && opts.emit == EmitKind::Executable;
            final_mod = session.materialize_merged(lto_opts, &global_diag);
            if (!final_mod)
            {
                result.timings.opt_lto_ms = ms_since(t_opt0, Clock::now());
                return false;
            }
        }
        else
        {
            final_mod = std::move(lowered_modules[0]);
            if (opts.opt_level != cg::OptLevel::O0)
            {
                if (!cg::optimize_module(*final_mod, opts.opt_level, opts.cpu))
                {
                    cg::diag_error_code(
                        &global_diag,
                        cg::DiagCode::BackendInvalidIr,
                        "IR optimization failed"
                    );
                    result.timings.opt_lto_ms = ms_since(t_opt0, Clock::now());
                    return false;
                }
            }
        }
        result.timings.opt_lto_ms = ms_since(t_opt0, Clock::now());

        if (opts.verify_ir && !cg::verify_module(*final_mod, &global_diag))
        {
            return false;
        }

        if (opts.dump_ir || opts.emit == EmitKind::Mir)
        {
            cg::ByteBuffer mir_buf;
            cg::print_module(*final_mod, mir_buf);
            result.mir_dump.assign(mir_buf.as_string_view());
            if (opts.emit == EmitKind::Mir)
            {
                result.output_bytes = std::move(mir_buf);
                return true;
            }
        }

        if (opts.emit == EmitKind::Bitcode || opts.emit == EmitKind::Bmi)
        {
            set_phase("codegen", opts.output_path);
            auto const     t_cg0   = Clock::now();
            cg::ByteBuffer encoded = cg::encode_mir(*final_mod);
            result.output_bytes = std::move(encoded);
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
            result.code_size          = result.output_bytes.size();
            return true;
        }

        // 3. Codegen / Link / JIT.
        set_phase("codegen", opts.output_path);
        cg::CompileOptions copt = cg::default_options();
        copt.os                 = opts.os;
        copt.format             = opts.obj_format;
        copt.cpu                = opts.cpu;
        copt.opt_level          = static_cast<std::uint32_t>(opts.opt_level);
        copt.verify             = opts.verify_ir;
        copt.optimize_ir        = false;  // already optimized above
        copt.use_sysv_abi =
            opts.use_sysv_abi || opts.platform == TargetPlatform::NextOS;
        copt.no_red_zone =
            opts.no_red_zone || opts.platform == TargetPlatform::NextOS;

        if (opts.dump_asm || opts.emit == EmitKind::Asm)
        {
            auto const     t_cg0 = Clock::now();
            cg::ByteBuffer asm_buf;
            if (!cg::compile_to_asm(*final_mod, copt, asm_buf, &global_diag))
            {
                return false;
            }
            result.asm_dump.assign(asm_buf.as_string_view());
            if (opts.emit == EmitKind::Asm)
            {
                result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
                result.output_bytes       = std::move(asm_buf);
                return true;
            }
        }

        auto const t_cg0 = Clock::now();
        if (opts.emit == EmitKind::JitRun)
        {
            set_phase("linking", opts.entry);
            auto jit =
                cg::jit_create(*final_mod, copt, opts.jit_host, &global_diag);
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
            if (!jit)
            {
                return false;
            }
            result.code_size = jit->code_size();
            void* entry_addr = jit->symbol(opts.entry);
            if (entry_addr == nullptr)
            {
                cg::diag_emit(
                    &global_diag,
                    cg::DiagCode::LinkerMissingEntryPoint,
                    std::format("entry symbol '{}' not found", opts.entry),
                    opts.entry
                );
                return false;
            }
            auto const t_run0         = Clock::now();
            auto       fn             = reinterpret_cast<int (*)()>(entry_addr);
            result.jit_exit_code      = fn();
            result.timings.jit_run_ms = ms_since(t_run0, Clock::now());
            return true;
        }

        if (opts.platform == TargetPlatform::NextOS && opts.emit == EmitKind::Executable)
        {
            set_phase("linking", opts.output_path);
            if (!detail::link_vela(opts, *final_mod, copt, result.output_bytes, global_diag))
                return false;
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
        }
        else if (opts.emit == EmitKind::Wasm)
        {
            if (!cg::compile_to_wasm(
                    *final_mod,
                    result.output_bytes,
                    &global_diag
                ))
            {
                return false;
            }
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
        }
        else if (opts.emit == EmitKind::Object
                 || (opts.emit == EmitKind::Executable && opts.os == cg::TargetOS::Linux))
        {
            bool const ok = cg::compile_to_object(
                *final_mod,
                copt,
                result.output_bytes,
                &global_diag
            );
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
            if (!ok)
                return false;
            if (opts.emit == EmitKind::Executable)
            {
                auto start = Clock::now();
                if (!detail::link_linux(opts, result.output_bytes, global_diag))
                    return false;
                result.timings.codegen_ms += ms_since(start, Clock::now());
            }
        }
        else
        {
            std::vector<std::string_view> libs;
            libs.reserve(opts.libraries.size());
            for (auto const& s : opts.libraries)
            {
                libs.push_back(s);
            }
            std::vector<std::string> effective_dlls = opts.dlls;
            if (opts.os == cg::TargetOS::Windows && opts.emit != EmitKind::Flat)
            {
                auto has_dll = [&](std::string_view name)
                {
                    for (auto const& existing : effective_dlls)
                    {
                        if (existing.size() != name.size())
                        {
                            continue;
                        }
                        bool eq = true;
                        for (std::size_t i = 0; i < name.size(); ++i)
                        {
                            char a = existing[i];
                            char b = name[i];
                            if (a >= 'A' && a <= 'Z')
                            {
                                a = static_cast<char>(a + ('a' - 'A'));
                            }
                            if (b >= 'A' && b <= 'Z')
                            {
                                b = static_cast<char>(b + ('a' - 'A'));
                            }
                            if (a != b)
                            {
                                eq = false;
                                break;
                            }
                        }
                        if (eq)
                        {
                            return true;
                        }
                    }
                    return false;
                };
                if (!has_dll("kernel32.dll"))
                {
                    effective_dlls.emplace_back("kernel32.dll");
                }
                if (!has_dll("ucrtbase.dll"))
                {
                    effective_dlls.emplace_back("ucrtbase.dll");
                }
            }
            std::vector<std::string_view> dll_views;
            dll_views.reserve(effective_dlls.size());
            for (auto const& s : effective_dlls)
            {
                dll_views.push_back(s);
            }
            cg::ImageOptions img{};
            img.kind       = (opts.emit == EmitKind::Flat) ? cg::ImageKind::Flat
                                                           : cg::ImageKind::PE;
            img.entry      = opts.entry;
            img.image_base = opts.image_base;
            img.include_bss   = opts.flat_include_bss;
            img.gui_subsystem = opts.gui_subsystem;
            img.dlls          = dll_views;
            img.dll_directory = opts.dll_directory;
            img.libraries     = libs;
            set_phase("linking", opts.output_path);
            std::array<cg::Module*, 1> mods{final_mod.get()};
            bool const                 ok = cg::link_image(
                mods,
                copt,
                img,
                result.output_bytes,
                &global_diag
            );
            result.timings.codegen_ms = ms_since(t_cg0, Clock::now());
            if (!ok)
            {
                return false;
            }
        }

        return true;
    }
}  // namespace light::driver
