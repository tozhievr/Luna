// LunaLint engine (RFC-0001 §8, §12, §15, §16, §17): runs a frontend session
// per program, applies rules with resolved configuration, merges, suppresses,
// baselines, plans and verifies fixes. The CLI and embedders call only this.
export module LunaLint.Engine;

import std;
import LunaLint.Json;
import LunaLint.Core;
import LunaLint.Text;
import LunaLint.Config;
import LunaLint.Report;
import LunaLint.Edits;
import LunaLint.Rules;
import LunaLint.Frontend;

export namespace lunalint::engine
{
    namespace fs = std::filesystem;

    // Exit codes, §17.1.
    enum Exit : int
    {
        Ok           = 0,
        Findings     = 1,
        Usage        = 2,
        Incomplete   = 3,
        Internal     = 4,
        WriteRefused = 5,
        Interrupted  = 130
    };

    // Priority 130 → 4 → 2 → 5 → 3 → 1 → 0.
    [[nodiscard]] inline int pick_exit(std::set<int> const& reasons)
    {
        for (int code : {130, 4, 2, 5, 3, 1})
        {
            if (reasons.contains(code))
            {
                return code;
            }
        }
        return 0;
    }

    struct CheckRequest
    {
        std::optional<fs::path>  project;  // build/lint.json
        std::optional<fs::path>  config;   // lint.toml
        std::vector<std::string> only;
        std::vector<std::string> files;  // --file or positional paths
        std::vector<std::string> programs;
        std::optional<fs::path>  baseline;
        bool                     new_only = false;
        std::string date;  // policy date for baseline expiry (YYYY-MM-DD)
        config::CommandOverrides cli;
        std::atomic<bool> const* cancel = nullptr;
    };

    struct UnitSource
    {
        std::string path;  // project-relative, '/' separated
        std::string text;
        std::string program;
        std::string dialect;
        std::string kind;
        std::string module_name;
        bool        semantic = true;
    };

    struct ProgramPlan
    {
        std::string             id;
        std::vector<UnitSource> units;
    };

    struct Analysis
    {
        report::Report                  report;
        config::Config                  cfg;
        std::optional<config::Manifest> manifest;
        std::vector<ProgramPlan>        plans;
        std::vector<std::string>        diagnostics;  // stderr lines
        std::set<int>                   reasons;
        std::map<std::string, UnitView>
            views;  // first view per path (tokens are program independent)
        // Embedders (compiler driver, language server) supply views produced by
        // their own frontend session.
        std::function<
            std::optional<UnitView>(UnitSource const&, std::string const&)>
            provider;
    };

    [[nodiscard]] inline std::unique_ptr<Registry> make_registry()
    {
        auto reg = std::make_unique<Registry>();
        if (auto e = rules::register_builtin(*reg))
        {
            throw std::logic_error("rule registry: " + *e);
        }
        return reg;
    }

    namespace detail
    {
        [[nodiscard]] inline std::string rel_to(
            fs::path const& root,
            fs::path const& p
        )
        {
            std::error_code ec;
            auto            abs = fs::weakly_canonical(p, ec);
            auto            r   = fs::relative(abs, root, ec);
            if (ec || r.empty() || *r.begin() == "..")
            {
                return text::normalize_path(abs.generic_string());
            }
            return text::normalize_path(r.generic_string());
        }

        struct Merged
        {
            report::Result result;
        };

        [[nodiscard]] inline std::string merge_key(report::Result const& x)
        {
            auto const& c = x.candidate;
            std::string k = std::format(
                "{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}",
                c.rule,
                c.rule_version,
                c.message,
                c.primary.file,
                c.primary.begin,
                c.primary.end,
                c.condition,
                c.anchor,
                to_string(c.evidence),
                to_string(x.severity),
                c.context,
                x.dialect.empty() ? "" : ""
            );
            for (auto const& [a, b] : c.arguments)
            {
                k += "|" + a + "=" + b;
            }
            return k;
        }
    }  // namespace detail

    inline void execute(
        Analysis&           A,
        CheckRequest const& req,
        Registry const&     reg
    );

    // Builds the program plans from the manifest or ad-hoc file list, then runs
    // everything. Never throws on user errors: they become exit reasons plus
    // stderr lines.
    [[nodiscard]] inline Analysis analyze(
        CheckRequest const& req,
        Registry const&     reg
    )
    {
        Analysis A;
        auto     fail = [&](int code, std::string msg)
        {
            A.reasons.insert(code);
            A.diagnostics.push_back(std::move(msg));
        };

        // ── 1. configuration, validated before any analysis (§14.3) ──
        std::vector<config::Problem> problems;
        fs::path                     root = fs::current_path();
        if (req.project)
        {
            auto m = config::load_manifest(*req.project, problems);
            if (m)
            {
                root       = m->root;
                A.manifest = std::move(m);
            }
        }
        if (req.config)
        {
            if (auto c = config::load_config(*req.config, problems))
            {
                A.cfg = std::move(*c);
            }
        }
        else if (A.manifest && fs::exists(A.manifest->root / "lint.toml"))
        {
            if (auto c = config::load_config(
                    A.manifest->root / "lint.toml",
                    problems
                ))
            {
                A.cfg = std::move(*c);
            }
        }
        if (problems.empty())
        {
            for (auto& p :
                 config::validate_against_registry(A.cfg, reg, req.cli))
            {
                problems.push_back(std::move(p));
            }
        }
        if (!problems.empty())
        {
            for (auto const& p : problems)
            {
                A.diagnostics.push_back(
                    std::format("error: {}: {}", p.where, p.message)
                );
            }
            A.reasons.insert(Usage);
            return A;
        }

        // ── 2. plans ──
        auto const wanted_file = [&](std::string const& path)
        {
            if (req.files.empty())
            {
                return true;
            }
            return std::ranges::any_of(
                req.files,
                [&](std::string const& f)
                {
                    return text::normalize_path(f) == path;
                }
            );
        };

        auto read_unit = [&](fs::path const& abs, UnitSource& u) -> bool
        {
            auto t = config::read_text_file(abs);
            if (!t)
            {
                fail(
                    Usage,
                    std::format("error: cannot read '{}'", abs.string())
                );
                return false;
            }
            u.text = std::move(*t);
            return true;
        };

        if (A.manifest)
        {
            A.report.mode = "project";
            for (auto const& prog : A.manifest->programs)
            {
                if (!req.programs.empty()
                    && std::ranges::find(req.programs, prog.id)
                           == req.programs.end())
                {
                    continue;
                }
                ProgramPlan plan{prog.id, {}};
                for (auto const& mu : prog.units)
                {
                    UnitSource u;
                    u.path        = mu.file;
                    u.program     = prog.id;
                    u.kind        = mu.kind;
                    u.module_name = (mu.kind == "module_interface")
                                        ? mu.module_name
                                        : std::string{};
                    u.dialect     = A.manifest->profiles.at(mu.profile).dialect;
                    if (!read_unit(A.manifest->root / mu.file, u))
                    {
                        continue;
                    }
                    plan.units.push_back(std::move(u));
                }
                A.plans.push_back(std::move(plan));
            }
            for (auto const& p : req.programs)
            {
                if (std::ranges::none_of(
                        A.manifest->programs,
                        [&](auto const& g)
                        {
                            return g.id == p;
                        }
                    ))
                {
                    fail(Usage, "error: unknown program '" + p + "'");
                }
            }
            for (auto const& f : req.files)
            {
                auto n     = text::normalize_path(f);
                bool known = std::ranges::any_of(
                    A.plans,
                    [&](ProgramPlan const& pl)
                    {
                        return std::ranges::any_of(
                            pl.units,
                            [&](UnitSource const& u)
                            {
                                return u.path == n;
                            }
                        );
                    }
                );
                if (!known)
                {
                    fail(
                        Usage,
                        "error: '" + f
                            + "' is not a unit of the selected programs"
                    );
                }
            }
        }
        else
        {
            A.report.mode = "ad-hoc";
            if (req.files.empty())
            {
                fail(Usage, "error: no input files and no --project");
            }
            ProgramPlan plan{"", {}};
            for (auto const& f : req.files)
            {
                UnitSource u;
                u.path     = text::normalize_path(f);
                u.semantic = false;  // no profile: textual rules only (§4.2)
                u.dialect  = "cpp26";
                u.kind     = "source";
                if (read_unit(fs::path(f), u))
                {
                    plan.units.push_back(std::move(u));
                }
            }
            A.plans.push_back(std::move(plan));
        }
        if (!A.reasons.empty())
        {
            return A;
        }

        execute(A, req, reg);
        return A;
    }

    inline void execute(
        Analysis&           A,
        CheckRequest const& req,
        Registry const&     reg
    )
    {
        auto fail = [&](int code, std::string msg)
        {
            A.reasons.insert(code);
            A.diagnostics.push_back(std::move(msg));
        };
        auto const wanted_file = [&](std::string const& path)
        {
            if (req.files.empty())
            {
                return true;
            }
            return std::ranges::any_of(
                req.files,
                [&](std::string const& f)
                {
                    return text::normalize_path(f) == path;
                }
            );
        };
        A.report.filtered = A.manifest.has_value() && !req.files.empty();
        for (auto const& f : req.files)
        {
            A.report.file_filter.push_back(text::normalize_path(f));
        }
        std::ranges::sort(A.report.file_filter);

        // ── 3. execution ──
        std::map<std::string, std::uint32_t> file_index;
        auto index_of = [&](UnitSource const& u) -> std::uint32_t
        {
            auto it = file_index.find(u.path);
            if (it != file_index.end())
            {
                return it->second;
            }
            auto id = static_cast<std::uint32_t>(A.report.files.size());
            report::FileData fd;
            fd.path   = u.path;
            fd.sha256 = text::sha256_hex(u.text);
            fd.bytes  = u.text;
            fd.lines  = text::LineIndex(u.text);
            A.report.files.push_back(std::move(fd));
            file_index[u.path] = id;
            return id;
        };

        std::map<std::string, report::CoverageRow> coverage;
        std::map<std::pair<std::string, std::string>, bool>
            incomplete_by_file_rule;  // (path, rule) → had gap
        std::map<std::string, report::Result> merged;
        std::vector<std::string>              merge_order;
        std::map<std::string, std::vector<report::Suppression>>
                              suppressions;  // path → list
        std::set<std::string> selected_rules;
        std::map<std::pair<std::string, std::string>, bool>
            rule_enabled_for;  // (path, rule)

        ProjectFacts facts = A.cfg.facts;
        facts.portable_to  = A.cfg.portable_to;

        // Folds one rule output into coverage, gaps and the merged candidate
        // set.
        auto absorb = [&](RuleDescriptor const&           d,
                          RuleOutput                      out,
                          Severity                        sev,
                          config::Policy const&           pol,
                          std::string const&              program,
                          std::string const&              dialect,
                          std::vector<std::string> const& touched)
        {
            auto& row   = coverage[d.id + '\0' + program];
            row.rule    = d.id;
            row.program = program;
            row.requested += out.requested;
            row.complete += out.complete;
            row.partial += out.partial;
            row.unavailable += out.unavailable;
            row.unknown_scope = row.unknown_scope || out.unknown_scope;
            if (!out.gaps.empty() || out.unknown_scope || out.partial
                || out.unavailable)
            {
                for (auto const& p : touched)
                {
                    incomplete_by_file_rule[{p, d.id}] = true;
                }
            }
            for (auto& g : out.gaps)
            {
                A.report.gaps.push_back(std::move(g));
            }

            for (auto& c : out.candidates)
            {
                // Behavioural rules publish only evidence at or above the
                // policy minimum.
                if (d.behavioural && c.evidence != Evidence::Fact
                    && c.evidence < pol.minimum_evidence)
                {
                    continue;
                }
                report::Result x;
                x.severity    = sev;
                x.programs    = program.empty()
                                    ? std::vector<std::string>{}
                                    : std::vector<std::string>{program};
                x.dialect     = dialect;
                x.candidate   = std::move(c);
                x.fingerprint = report::fingerprint_of(x.candidate);
                auto key      = detail::merge_key(x);
                if (auto m = merged.find(key); m != merged.end())
                {
                    for (auto const& p : x.programs)
                    {
                        if (std::ranges::find(m->second.programs, p)
                            == m->second.programs.end())
                        {
                            m->second.programs.push_back(p);
                        }
                    }
                }
                else
                {
                    merge_order.push_back(key);
                    merged.emplace(key, std::move(x));
                }
            }
        };

        for (auto const& plan : A.plans)
        {
            if (!plan.id.empty())
            {
                A.report.programs.push_back(plan.id);
            }
            frontend::ProgramSession        session("en");
            std::deque<UnitView>            plan_views;
            std::map<std::string, Severity> program_rules;
            config::Policy                  program_policy = A.cfg.policy;

            // A missing external interface is a visible gap, not a silent skip
            // (§4.2).
            if (A.manifest)
            {
                std::set<std::string> seen_iface;
                for (auto const& prog : A.manifest->programs)
                {
                    if (prog.id != plan.id)
                    {
                        continue;
                    }
                    for (auto const& mu : prog.units)
                    {
                        auto const& pr = A.manifest->profiles.at(mu.profile);
                        for (auto const& [name, mp] : pr.modules)
                        {
                            if (!seen_iface.insert(name).second)
                            {
                                continue;
                            }
                            if (!fs::exists(
                                    A.manifest->root / mp.interface_path
                                ))
                            {
                                A.report.gaps.push_back(
                                    Gap{"(frontend)",
                                        plan.id,
                                        "program",
                                        GapReason::UnavailableInterface,
                                        "interface of module '" + name + "' at "
                                            + mp.interface_path,
                                        "build or provide the interface "
                                        "artifact for this target",
                                        0}
                                );
                            }
                        }
                    }
                }
            }

            for (auto const& u : plan.units)
            {
                if (req.cancel && req.cancel->load())
                {
                    A.reasons.insert(Interrupted);
                    A.report.status = "cancelled";
                    break;
                }
                auto                idx = index_of(u);
                frontend::UnitInput in;
                in.path        = u.path;
                in.text        = u.text;
                in.program     = plan.id;
                in.dialect     = u.dialect;
                in.unit_key    = u.path + "#" + plan.id;
                in.module_name = u.module_name;
                in.semantic    = u.semantic;

                UnitView view;
                try
                {
                    if (A.provider)
                    {
                        auto v = A.provider(u, plan.id);
                        if (!v)
                        {
                            fail(
                                Internal,
                                "embedder supplied no view for " + u.path
                            );
                            continue;
                        }
                        view      = std::move(*v);
                        view.file = idx;
                    }
                    else
                    {
                        view = session.add_unit(in, idx);
                    }
                }
                catch (std::exception const& e)
                {
                    fail(
                        Internal,
                        std::string("internal error in frontend view: ")
                            + e.what()
                    );
                    continue;
                }
                view.named_module = u.kind.starts_with("module");
                if (!A.views.contains(u.path))
                {
                    A.views[u.path] = view;
                }

                for (auto const& l : view.language)
                {
                    A.report.language.push_back({idx, plan.id, l});
                }

                auto resolved = config::resolve(A.cfg, reg, u.path, req.cli);
                if (resolved.excluded || !wanted_file(u.path))
                {
                    plan_views.push_back(std::move(view));
                    continue;
                }

                auto subs = A.cfg.policy.allow_inline_suppression
                                ? report::scan_suppressions(view, reg)
                                : std::vector<report::Suppression>{};
                if (!suppressions.contains(u.path))
                {
                    suppressions[u.path] = subs;
                }

                for (auto const* rule : reg.all())
                {
                    auto const& d  = rule->descriptor();
                    auto        it = resolved.level.find(d.id);
                    rule_enabled_for[{u.path, d.id}] =
                        it != resolved.level.end();
                    if (it == resolved.level.end())
                    {
                        continue;
                    }
                    selected_rules.insert(d.id);
                    if (d.scope == Scope::Program)
                    {
                        program_rules[d.id] =
                            it->second;  // evaluated once per program, after
                                         // all units
                        program_policy = resolved.policy;
                        continue;
                    }

                    RuleOutput out;
                    try
                    {
                        rule->check(
                            RuleContext{view, resolved.style, &facts},
                            out
                        );
                    }
                    catch (std::exception const& e)
                    {
                        // A failing rule never poisons the others; the object
                        // count stays unknown.
                        out               = RuleOutput{};
                        out.unknown_scope = true;
                        out.gaps.push_back(make_gap(
                            d.id,
                            view,
                            GapReason::WorkerFailure,
                            std::string("rule raised: ") + e.what(),
                            "report this as a LunaLint defect"
                        ));
                        fail(
                            Internal,
                            std::format(
                                "internal error: rule '{}' failed on {}: {}",
                                d.id,
                                u.path,
                                e.what()
                            )
                        );
                    }
                    absorb(
                        d,
                        std::move(out),
                        it->second,
                        resolved.policy,
                        plan.id,
                        u.dialect,
                        {u.path}
                    );
                }
                plan_views.push_back(std::move(view));
            }

            // Program-scope rules see every unit of the program at once (RFC
            // §11.4).
            if (!program_rules.empty() && !plan.units.empty())
            {
                ProgramContext pc;
                for (auto const& v : plan_views)
                {
                    pc.units.push_back(&v);
                }
                pc.project        = &facts;
                pc.link_set_known = A.manifest.has_value() && !plan.id.empty();
                pc.program        = plan.id;
                std::vector<std::string> paths;
                for (auto const& v : plan_views)
                {
                    paths.push_back(v.path);
                }
                for (auto const* rule : reg.all())
                {
                    auto const& d  = rule->descriptor();
                    auto        it = program_rules.find(d.id);
                    if (it == program_rules.end())
                    {
                        continue;
                    }
                    RuleOutput out;
                    try
                    {
                        rule->check_program(pc, out);
                    }
                    catch (std::exception const& e)
                    {
                        out               = RuleOutput{};
                        out.unknown_scope = true;
                        out.gaps.push_back(
                            Gap{d.id,
                                plan.id,
                                "program",
                                GapReason::WorkerFailure,
                                std::string("rule raised: ") + e.what(),
                                "report this as a LunaLint defect",
                                0}
                        );
                        fail(
                            Internal,
                            std::format(
                                "internal error: rule '{}' failed on program "
                                "'{}': {}",
                                d.id,
                                plan.id,
                                e.what()
                            )
                        );
                    }
                    // Primary findings of excluded or unselected files stay
                    // hidden; their facts were still used.
                    std::erase_if(
                        out.candidates,
                        [&](Candidate const& c)
                        {
                            auto const& path =
                                A.report.files.at(c.primary.file).path;
                            return config::resolve(A.cfg, reg, path, req.cli)
                                       .excluded
                                   || !wanted_file(path);
                        }
                    );
                    absorb(
                        d,
                        std::move(out),
                        it->second,
                        program_policy,
                        plan.id,
                        plan.units.front().dialect,
                        paths
                    );
                }
            }
        }

        for (auto& [_, row] : coverage)
        {
            A.report.coverage.push_back(row);
        }
        for (auto const& id : selected_rules)
        {
            A.report.selection.push_back(id);
        }

        // ── 4. suppressions ──
        std::vector<report::Result> results;
        for (auto const& k : merge_order)
        {
            results.push_back(std::move(merged.at(k)));
        }

        std::vector<report::Result> notices;
        for (auto& [path, subs] : suppressions)
        {
            auto fi = file_index.at(path);
            for (auto& s : subs)
            {
                auto notice =
                    [&](std::string                                      key,
                        std::vector<std::pair<std::string, std::string>> args)
                {
                    report::Result n;
                    n.service             = true;
                    n.severity            = Severity::Warning;
                    n.candidate.rule      = "lint.suppression";
                    n.candidate.message   = std::move(key);
                    n.candidate.arguments = std::move(args);
                    n.candidate.primary   = s.comment;
                    n.candidate.anchor    = "suppression";
                    n.candidate.owner     = path;
                    n.candidate.context   = s.rule;
                    n.fingerprint         = report::fingerprint_of(n.candidate);
                    notices.push_back(std::move(n));
                };
                if (!s.valid)
                {
                    notice(s.notice_key, s.notice_args);
                    continue;
                }
                auto en = rule_enabled_for.find({path, s.rule});
                if (en == rule_enabled_for.end() || !en->second)
                {
                    notice("inapplicable", {{"rule", s.rule}});
                    continue;
                }
                for (auto it = results.begin(); it != results.end();)
                {
                    auto const& c = it->candidate;
                    if (!it->service && c.rule == s.rule && c.primary.file == fi
                        && c.primary.begin >= s.target_begin
                        && c.primary.begin < s.target_end)
                    {
                        A.report.suppressed.push_back(
                            {c.rule, c.primary, s.reason, it->fingerprint}
                        );
                        s.used = true;
                        it     = results.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
                // Stale only if the area was fully checked (§15.3).
                if (!s.used
                    && !incomplete_by_file_rule.contains({path, s.rule}))
                {
                    notice("stale", {{"rule", s.rule}});
                }
            }
        }
        for (auto& n : notices)
        {
            results.push_back(std::move(n));
        }
        A.report.results = std::move(results);
        report::canonicalize(A.report);

        // ── 5. baseline ──
        if (req.baseline)
        {
            auto bt = config::read_text_file(*req.baseline);
            if (!bt)
            {
                fail(
                    Usage,
                    "error: cannot read baseline '" + req.baseline->string()
                        + "'"
                );
            }
            else
            {
                std::string err;
                auto        b = report::load_baseline(*bt, err);
                if (!b)
                {
                    fail(Usage, "error: baseline: " + err);
                }
                else
                {
                    bool needs_date = std::ranges::any_of(
                        b->entries,
                        [](auto const& e)
                        {
                            return !e.expires.empty();
                        }
                    );
                    if (!req.date.empty() && !report::valid_date(req.date))
                    {
                        fail(Usage, "error: --date must look like YYYY-MM-DD");
                    }
                    else if (needs_date && req.date.empty())
                    {
                        fail(
                            Usage,
                            "error: the baseline has expiry dates; pass --date "
                            "YYYY-MM-DD (the policy date is an explicit input)"
                        );
                    }
                    else
                    {
                        report::apply_baseline(A.report, *b, req.date);
                        if (req.new_only)
                        {
                            auto before = A.report.results.size();
                            std::erase_if(
                                A.report.results,
                                [](report::Result const& x)
                                {
                                    return x.baseline == "accepted";
                                }
                            );
                            A.report.accepted_by_baseline =
                                before - A.report.results.size();
                        }
                    }
                }
            }
        }
        else if (req.new_only)
        {
            fail(Usage, "error: --new-only requires --baseline");
        }

        // ── 6. status ──
        bool partial = !A.report.gaps.empty();
        for (auto const& c : A.report.coverage)
        {
            if (c.partial || c.unavailable || c.unknown_scope
                || c.requested != c.complete + c.partial + c.unavailable)
            {
                partial = true;
            }
        }
        if (A.report.status != "cancelled")
        {
            A.report.status = partial ? "partial" : "complete";
        }
    }

    // ───────────────────────── embedding (RFC §17.3) ─────────────────────────

    // Default configuration for in-process use when no lint.toml exists.
    [[nodiscard]] inline config::Config embedded_default_config()
    {
        config::Config c;
        c.profiles = {"correctness", "lowercase-32"};
        c.policy.require_complete =
            false;  // the compiler's exit status never depends on completeness
        return c;
    }

    // Looks for `explicit_path`, then for lint.toml in `start` and its parents.
    [[nodiscard]] inline config::Config load_embedded_config(
        fs::path                      start,
        std::string const&            explicit_path,
        std::vector<config::Problem>& problems
    )
    {
        fs::path found;
        if (!explicit_path.empty())
        {
            found = explicit_path;
        }
        else
        {
            std::error_code ec;
            auto            dir = fs::absolute(start, ec);
            if (!fs::is_directory(dir, ec))
            {
                dir = dir.parent_path();
            }
            while (!dir.empty())
            {
                if (fs::exists(dir / "lint.toml", ec))
                {
                    found = dir / "lint.toml";
                    break;
                }
                auto parent = dir.parent_path();
                if (parent == dir)
                {
                    break;
                }
                dir = parent;
            }
        }
        if (found.empty())
        {
            return embedded_default_config();
        }
        if (auto c = config::load_config(found, problems))
        {
            return std::move(*c);
        }
        return embedded_default_config();
    }

    // Lints units that a host already parsed and analysed (no second parse).
    [[nodiscard]] inline Analysis lint_views(
        std::vector<UnitView> views,
        config::Config        cfg,
        std::string const&    program,
        Registry const&       reg,
        CheckRequest          req = {}
    )
    {
        Analysis A;
        A.cfg = std::move(cfg);
        std::vector<config::Problem> problems =
            config::validate_against_registry(A.cfg, reg, req.cli);
        if (!problems.empty())
        {
            for (auto const& p : problems)
            {
                A.diagnostics.push_back("error: " + p.where + ": " + p.message);
            }
            A.reasons.insert(Usage);
            return A;
        }
        A.report.mode = "embedded";
        ProgramPlan plan{program, {}};
        auto shared = std::make_shared<std::map<std::string, UnitView>>();
        for (auto& v : views)
        {
            UnitSource u;
            u.path    = v.path;
            u.text    = v.bytes;
            u.program = program;
            u.dialect = v.dialect;
            u.kind    = "source";
            plan.units.push_back(std::move(u));
            (*shared)[v.path] = std::move(v);
        }
        A.plans.push_back(std::move(plan));
        A.provider = [shared](UnitSource const& u, std::string const&)
            -> std::optional<UnitView>
        {
            auto it = shared->find(u.path);
            if (it == shared->end())
            {
                return std::nullopt;
            }
            return std::move(it->second);
        };
        execute(A, req, reg);
        return A;
    }

    // Flat, host-friendly projection of a report (compiler diagnostics, LSP
    // code actions).
    struct Finding
    {
        std::string path;
        std::string rule_id;
        int         severity = 1;  // 0 note, 1 warning, 2 error
        std::size_t line = 1, col = 1, end_line = 1,
                    end_col = 2;  // 1-based, end exclusive, scalar columns
        std::string message;
        std::string fix_title;
        std::string fix_replacement;
        bool        service    = false;
        std::size_t byte_begin = 0, byte_end = 0;
    };

    [[nodiscard]] inline std::vector<Finding> flatten(
        Analysis const&    A,
        std::string const& lang
    )
    {
        std::vector<Finding> out;
        for (auto const& x : A.report.results)
        {
            auto const& c = x.candidate;
            auto const& f = A.report.files.at(c.primary.file);
            Finding     r;
            r.path        = f.path;
            r.byte_begin  = c.primary.begin;
            r.byte_end    = c.primary.end;
            r.service     = x.service;
            r.rule_id     = x.service ? "lint.suppression" : c.rule;
            r.severity    = x.severity == Severity::Error     ? 2
                            : x.severity == Severity::Warning ? 1
                                                              : 0;
            auto [l, col] = A.report.line_col(c.primary);
            r.line        = l;
            r.col         = col;
            auto end_off  = c.primary.end > c.primary.begin
                                ? c.primary.end
                                : c.primary.begin + 1;
            auto el    = f.lines.line_of(static_cast<std::size_t>(end_off - 1));
            r.end_line = el + 1;
            r.end_col  = text::scalar_column(
                             f.bytes,
                             f.lines,
                             static_cast<std::size_t>(end_off - 1)
                         )
                         + 1;
            r.message  = report::render_message(
                x.service ? "lint.suppression" : c.rule,
                c.message,
                c.arguments,
                lang
            );
            if (c.fixes.size() == 1 && c.fixes[0].edits.size() == 1)
            {
                auto const& e = c.fixes[0].edits[0];
                if (e.begin == c.primary.begin && e.end == c.primary.end
                    && e.replacement.empty()
                    && c.rule == "style.trailing-space")
                {
                    r.fix_title = lang == "ru" ? "Удалить хвостовые пробелы"
                                               : "Remove trailing whitespace";
                    r.fix_replacement = "";
                }
            }
            out.push_back(std::move(r));
        }
        return out;
    }

    // Decides the process exit code from policy (§17.1).
    [[nodiscard]] inline int decide_exit(
        Analysis&           A,
        CheckRequest const& req,
        Registry const&     reg
    )
    {
        auto        reasons  = A.reasons;
        auto        resolved = config::resolve(A.cfg, reg, "", req.cli);
        auto const& pol      = resolved.policy;
        if (!reasons.contains(Usage))
        {
            for (auto const& x : A.report.results)
            {
                if (x.severity >= pol.fail_on && x.severity != Severity::Off)
                {
                    reasons.insert(Findings);
                    break;
                }
            }
            for (auto const& l : A.report.language)
            {
                if (l.diag.severity == "error"
                    && pol.fail_on <= Severity::Error)
                {
                    reasons.insert(Findings);
                    break;
                }
            }
            if (pol.require_complete && A.report.status == "partial")
            {
                reasons.insert(Incomplete);
            }
        }
        return pick_exit(reasons);
    }

    // ───────────────────────── fixes (§16) ─────────────────────────

    struct FixItem
    {
        std::string       path;
        FixPlan           plan;
        edits::GroupCheck check;
    };

    struct FixOutcome
    {
        std::vector<FixItem>               items;
        std::map<std::string, std::string> patched;  // path → new bytes
        std::map<std::string, std::string>
                                 original;  // path → bytes at analysis
        std::vector<std::string> messages;
        std::set<int>            reasons;
    };

    // Compares the analysis before and after a candidate patch (§16.2 steps
    // 5–6). Returns an empty string when every invariant holds.
    [[nodiscard]] inline std::string compare_after_fix(
        Analysis const&                                     before,
        Analysis const&                                     after,
        std::string const&                                  path,
        std::vector<FixPlan> const&                         groups,
        std::vector<Edit> const&                            all,
        std::map<std::string, report::Result const*> const& owner
    )
    {
        if (!after.reasons.empty())
        {
            return "re-analysis of the verification snapshot failed";
        }
        auto key = [&](report::Report const& r, report::Result const& x)
        {
            return std::format(
                "{}|{}|{}",
                x.candidate.rule,
                x.fingerprint,
                r.files.at(x.candidate.primary.file).path
            );
        };
        std::multiset<std::string> b, a, targets;
        for (auto const& x : before.report.results)
        {
            b.insert(key(before.report, x));
        }
        for (auto const& x : after.report.results)
        {
            a.insert(key(after.report, x));
        }
        for (auto const& g : groups)
        {
            if (auto it = owner.find(g.group_id); it != owner.end())
            {
                targets.insert(key(before.report, *it->second));
            }
        }
        for (auto const& t : targets)
        {
            auto it = b.find(t);
            if (it == b.end())
            {
                return "internal: target finding missing from the baseline "
                       "analysis";
            }
            b.erase(it);
        }
        // New findings (not explained by the target) are forbidden.
        std::multiset<std::string> extra;
        std::ranges::set_difference(a, b, std::inserter(extra, extra.end()));
        if (!extra.empty())
        {
            return "a new finding appears after the edit: " + *extra.begin();
        }
        // Findings that vanish must be line-length findings on an edited line
        // (whitespace counts as width).
        std::multiset<std::string> lost;
        std::ranges::set_difference(b, a, std::inserter(lost, lost.end()));
        for (auto const& l : lost)
        {
            if (!l.starts_with("style.line-length|"))
            {
                return "an unrelated finding disappeared: " + l;
            }
        }
        if (before.report.language.size() != after.report.language.size())
        {
            return "the set of compiler diagnostics changed";
        }
        {
            std::multiset<std::string> lb, la;
            for (auto const& l : before.report.language)
            {
                lb.insert(
                    l.diag.severity + "|" + l.diag.code + "|" + l.diag.message
                    + "|" + l.program
                );
            }
            for (auto const& l : after.report.language)
            {
                la.insert(
                    l.diag.severity + "|" + l.diag.code + "|" + l.diag.message
                    + "|" + l.program
                );
            }
            if (lb != la)
            {
                return "the set of compiler diagnostics changed";
            }
        }
        if (before.report.coverage.size() != after.report.coverage.size())
        {
            return "coverage rows changed";
        }
        for (std::size_t i = 0; i < before.report.coverage.size(); ++i)
        {
            auto const& x = before.report.coverage[i];
            auto const& y = after.report.coverage[i];
            if (x.rule != y.rule || x.program != y.program
                || x.requested != y.requested || x.partial != y.partial
                || x.unavailable != y.unavailable
                || x.unknown_scope != y.unknown_scope)
            {
                return "coverage changed for " + x.rule;
            }
        }
        if (before.report.status != after.report.status)
        {
            return "completeness status changed";
        }
        // Semantic facts: declarations (names, kinds) must be identical.
        if (auto it = before.views.find(path); it != before.views.end())
        {
            auto jt = after.views.find(path);
            if (jt == after.views.end())
            {
                return "verification snapshot lost the unit";
            }
            auto const& d1 = it->second.decls;
            auto const& d2 = jt->second.decls;
            if (d1.ready() != d2.ready() || d1.value.size() != d2.value.size())
            {
                return "declared names changed";
            }
            for (std::size_t i = 0; i < d1.value.size(); ++i)
            {
                if (d1.value[i].spelling != d2.value[i].spelling
                    || d1.value[i].kind != d2.value[i].kind)
                {
                    return "declared names changed";
                }
            }
            if (it->second.semantic_status != jt->second.semantic_status)
            {
                return "semantic status changed";
            }
        }
        (void)all;
        return {};
    }

    // Plans, orders and verifies fixes of the requested class. Nothing is
    // written here.
    [[nodiscard]] inline FixOutcome plan_fixes(
        Analysis&           A,
        CheckRequest const& req,
        Registry const&     reg,
        FixClass            want
    )
    {
        FixOutcome F;
        // Collect plans from results.
        std::vector<FixPlan>                         plans;
        std::map<std::string, report::Result const*> plan_owner;
        for (auto const& x : A.report.results)
        {
            for (auto const& p : x.candidate.fixes)
            {
                if (p.klass == FixClass::None)
                {
                    continue;
                }
                if (want == FixClass::Automatic
                    && p.klass != FixClass::Automatic)
                {
                    continue;
                }
                plans.push_back(p);
                plan_owner[p.group_id] = &x;
            }
        }
        std::ranges::sort(
            plans,
            [](FixPlan const& a, FixPlan const& b)
            {
                return a.group_id < b.group_id;
            }
        );
        plans.erase(
            std::unique(
                plans.begin(),
                plans.end(),
                [](FixPlan const& a, FixPlan const& b)
                {
                    return a.group_id == b.group_id;
                }
            ),
            plans.end()
        );

        auto conflicts = edits::find_conflicts(plans);

        // Declared external byte consumers forbid automatic rewriting (§16.2
        // step 4, §4.1).
        auto protected_path =
            [&](std::string const& path) -> std::optional<std::string>
        {
            if (!A.manifest)
            {
                return std::nullopt;
            }
            for (auto const& ru : A.manifest->resource_users)
            {
                if (ru.path == path)
                {
                    return "declared external consumer '" + ru.consumer + "' ("
                           + ru.mode + ")";
                }
            }
            return std::nullopt;
        };

        std::map<std::string, std::vector<FixPlan>> by_file;
        for (auto& p : plans)
        {
            auto    path = A.report.files.at(p.edits.front().file).path;
            FixItem it;
            it.path           = path;
            it.plan           = p;
            it.check.group_id = p.group_id;
            it.check.rule     = p.rule;
            if (conflicts.contains(p.group_id))
            {
                it.check.outcome = edits::Outcome::Conflict;
                it.check.reason  = "overlaps another edit group";
            }
            else if (
                auto pr = protected_path(path);
                pr && p.klass == FixClass::Automatic
            )
            {
                it.check.outcome = edits::Outcome::Rejected;
                it.check.reason  = *pr;
            }
            else if (A.report.mode == "ad-hoc" && false)
            {
            }
            else
            {
                // Step 1: freshness against the bytes on disk right now.
                fs::path abs =
                    A.manifest ? A.manifest->root / path : fs::path(path);
                auto cur = config::read_text_file(abs);
                if (!cur)
                {
                    it.check.outcome = edits::Outcome::Stale;
                    it.check.reason  = "cannot read the file";
                }
                else if (
                    text::sha256_hex(*cur)
                    != A.report.files.at(p.edits.front().file).sha256
                )
                {
                    it.check.outcome = edits::Outcome::Stale;
                    it.check.reason  = "the file changed since the analysis";
                }
                else if (auto e = edits::check_fresh(*cur, p.edits))
                {
                    it.check.outcome = edits::Outcome::Stale;
                    it.check.reason  = *e;
                }
                else
                {
                    it.check.outcome =
                        edits::Outcome::Verified;  // provisional: verified
                                                   // below
                }
            }
            if (it.check.outcome == edits::Outcome::Verified)
            {
                by_file[path].push_back(p);
            }
            F.items.push_back(std::move(it));
        }

        // Steps 3–6 per file on an in-memory verification snapshot.
        for (auto& [path, group] : by_file)
        {
            auto const& base =
                A.report.files.at(group.front().edits.front().file);
            F.original[path] = base.bytes;
            std::vector<Edit> all;
            for (auto const& g : group)
            {
                for (auto const& e : g.edits)
                {
                    all.push_back(e);
                }
            }
            // identical edits merge
            std::ranges::sort(
                all,
                [](Edit const& a, Edit const& b)
                {
                    return std::tie(a.begin, a.end) < std::tie(b.begin, b.end);
                }
            );
            all.erase(
                std::unique(
                    all.begin(),
                    all.end(),
                    [](Edit const& a, Edit const& b)
                    {
                        return a.begin == b.begin && a.end == b.end
                               && a.replacement == b.replacement;
                    }
                ),
                all.end()
            );
            auto patched = edits::apply(base.bytes, all);

            std::vector<std::string> invariants;
            std::string              failure;

            // Step 4: token-level equivalence (needs a lexer-only snapshot of
            // both texts).
            {
                frontend::ProgramSession s1("en"), s2("en");
                frontend::UnitInput      a, b;
                a.path = b.path = path;
                a.text          = base.bytes;
                b.text          = patched;
                a.semantic = b.semantic = false;
                auto va                 = s1.add_unit(a, 0);
                auto vb                 = s2.add_unit(b, 0);
                if (auto why = edits::same_token_sequence(va, vb))
                {
                    failure = "lexical equivalence failed: " + *why;
                }
                else
                {
                    invariants.push_back("tokens-identical-modulo-whitespace");
                }
            }

            // Step 5–6: rerun the whole analysis (all programs that contain the
            // file) on the patched snapshot.
            if (failure.empty())
            {
                Analysis A2;
                A2.cfg      = A.cfg;
                A2.manifest = A.manifest;
                A2.plans    = A.plans;
                for (auto& pl : A2.plans)
                {
                    for (auto& u : pl.units)
                    {
                        if (u.path == path)
                        {
                            u.text = patched;
                        }
                    }
                }
                CheckRequest r2 = req;
                r2.baseline.reset();
                r2.new_only = false;
                execute(A2, r2, reg);
                failure =
                    compare_after_fix(A, A2, path, group, all, plan_owner);
                if (failure.empty())
                {
                    invariants.push_back("no-new-errors");
                    invariants.push_back("no-new-findings-outside-target");
                    invariants.push_back("coverage-unchanged");
                    invariants.push_back("target-finding-gone");
                    invariants.push_back("re-proposal-empty");
                }
            }
            if (!failure.empty())
            {
                for (auto& it : F.items)
                {
                    if (it.path == path
                        && it.check.outcome == edits::Outcome::Verified)
                    {
                        it.check.outcome = edits::Outcome::Rejected;
                        it.check.reason  = failure;
                    }
                }
                continue;
            }
            for (auto& it : F.items)
            {
                if (it.path == path
                    && it.check.outcome == edits::Outcome::Verified)
                {
                    it.check.invariants = invariants;
                }
            }
            F.patched[path] = std::move(patched);
        }
        return F;
    }
}  // namespace lunalint::engine
