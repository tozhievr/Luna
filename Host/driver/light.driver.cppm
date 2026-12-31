export module light.driver;

import std;
export import light.driver.options;
export import light.driver.diagnostics;
export import light.driver.files;
export import light.driver.cache;

export namespace light::driver
{
    class CompilerDriver final
    {
      public:

        struct ExecutionPhaseTracker
        {
            std::string phase = "cli";
            std::string file;
        };

        // Frontend failures (budgets, internal invariants) become one
        // diagnostic and a failed result.
        [[nodiscard]] DriverResult run(DriverOptions const& opts) const
        {
            ExecutionPhaseTracker tracker{};
            try
            {
                if (opts.emit == EmitKind::JitRun && opts.os != cg::host_os)
                {
                    auto native     = opts;
                    native.os       = cg::host_os;
                    native.platform = cg::host_os == cg::TargetOS::Linux
                                          ? TargetPlatform::Linux
                                          : TargetPlatform::Win11;
                    return run_unguarded_with_tracker(native, &tracker);
                }
                return run_unguarded_with_tracker(opts, &tracker);
            }
            catch (std::exception const& e)
            {
                return failed_result(opts, e.what(), tracker);
            }
            catch (...)
            {
                return failed_result(opts, "unknown internal error", tracker);
            }
        }

      private:

        [[nodiscard]] static DriverResult failed_result(
            DriverOptions const&         opts,
            std::string_view             what,
            ExecutionPhaseTracker const& tracker
        )
        {
            DriverResult r;
            r.ok          = false;
            r.error_count = 1;
            std::string active_file =
                !tracker.file.empty()
                    ? tracker.file
                    : (opts.inputs.empty() ? std::string("<input>")
                                           : opts.inputs.front().name);
            auto const ec = diagnostics::ErrorCode::InternalUnexpectedException;
            auto const* desc = diagnostics::FindDescriptor(ec);

            diagnostics::DiagnosticsEngineRequest req{};
            req.msg = diagnostics::DiagnosticEngineMessageProps::Make(
                ec,
                opts.language
            );
            req.filename               = active_file;
            req.primary_range.filename = active_file;
            if (desc != nullptr)
            {
                if (desc->argument_count == 1u)
                {
                    req.arguments.emplace_back(
                        what.empty() ? "unknown error" : what
                    );
                }
                else if (desc->argument_count >= 2u)
                {
                    req.arguments.emplace_back(tracker.phase);
                    req.arguments.emplace_back(
                        what.empty() ? "unknown error" : what
                    );
                    while (req.arguments.size() < desc->argument_count)
                    {
                        req.arguments.emplace_back("");
                    }
                }
            }
            req.note =
                std::format("phase: {}, file: {}", tracker.phase, active_file);

            diagnostics::DiagnosticEvent ev{};
            ev.severity  = req.msg.m_sev;
            ev.request   = req;
            ev.stable_id = diagnostics::StableDiagnosticId(ec);
            if (auto formatted = diagnostics::FormatDiagnosticMessage(
                    ec,
                    opts.language,
                    req.arguments
                ))
            {
                ev.message = std::move(*formatted);
            }
            else
            {
                ev.message = std::format(
                    "Unexpected internal exception ({}): {}",
                    tracker.phase,
                    what
                );
            }

            std::unordered_map<std::string, std::string> empty_sources;
            std::string                                  json_ev =
                format_diagnostic_json(ev, empty_sources, opts.language);
            r.diagnostics_log.push_back(ev);
            r.json_diagnostics.push_back(json_ev);
            if (opts.hooks.on_diagnostic)
            {
                opts.hooks.on_diagnostic(ev);
            }
            if (opts.diag_stream != nullptr)
            {
                if (opts.diag_format == DiagFormat::Json
                    || opts.diag_format == DiagFormat::Gelly)
                {
                    *opts.diag_stream << json_ev << "\n";
                }
                else
                {
                    detail::render_diagnostic(
                        *opts.diag_stream,
                        ev,
                        empty_sources,
                        opts.color != ColorMode::Never,
                        opts.language
                    );
                }
            }
            return r;
        }

      public:

        [[nodiscard]] DriverResult run_unguarded(
            DriverOptions const& opts
        ) const
        {
            return run_unguarded_with_tracker(opts, nullptr);
        }

      private:

        static bool generate_output(
            DriverOptions const&                      opts,
            DriverResult&                             result,
            std::vector<std::unique_ptr<cg::Module>>& lowered_modules,
            cg::Diag&                                 global_diag,
            ExecutionPhaseTracker*                    tracker
        );

        [[nodiscard]] DriverResult run_unguarded_with_tracker(
            DriverOptions const&   opts,
            ExecutionPhaseTracker* tracker
        ) const;
    };

}  // namespace light::driver
