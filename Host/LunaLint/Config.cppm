// LunaLint configuration (RFC-0001 §4, §14): build manifest v1 and lint.toml.
// All schema errors are reported before any analysis starts.
export module LunaLint.Config;

import std;
import LunaLint.Json;
import LunaLint.Core;
import LunaLint.Text;

export namespace lunalint::config
{
    // ───────────────────────── manifest v1 (§4.1) ─────────────────────────

    struct ModuleProvider
    {
        std::string interface_path;
        std::string provider;
    };

    struct Profile
    {
        std::string                           name;
        std::string                           dialect;
        std::vector<std::string>              defect_reports;
        std::vector<std::string>              extensions;
        std::string                           target;
        std::map<std::string, ModuleProvider> modules;
        std::vector<std::string>              contract_modes;
        std::string                           standard_library;
    };

    struct ManifestUnit
    {
        std::string file;  // normalised, relative to root
        std::string profile;
        std::string kind;  // source | module_interface | module_partition |
                           // module_implementation
        std::string module_name;
        std::string partition;
    };

    struct Program
    {
        std::string               id;
        std::vector<ManifestUnit> units;
    };

    struct ResourceUser
    {
        std::string path;
        std::string consumer;
        std::string mode;  // bytes | unknown
    };

    struct Manifest
    {
        std::filesystem::path          manifest_path;
        std::filesystem::path          root;  // absolute
        std::map<std::string, Profile> profiles;
        std::vector<Program>           programs;
        std::vector<ResourceUser>      resource_users;
    };

    struct Problem
    {
        std::string where;
        std::string message;
    };

    [[nodiscard]] inline std::optional<std::string> read_text_file(
        std::filesystem::path const& p
    )
    {
        std::ifstream f(p, std::ios::binary);
        if (!f)
        {
            return std::nullopt;
        }
        std::string s(
            (std::istreambuf_iterator<char>(f)),
            std::istreambuf_iterator<char>()
        );
        return s;
    }

    [[nodiscard]] inline std::string str_field(
        json::Value const& o,
        std::string_view   k
    )
    {
        auto const* v = o.find(k);
        return v && v->is_string() ? v->as_string() : std::string{};
    }

    [[nodiscard]] inline std::vector<std::string> str_array(
        json::Value const* v
    )
    {
        std::vector<std::string> out;
        if (v && v->is_array())
        {
            for (auto const& x : v->items())
            {
                if (x.is_string())
                {
                    out.push_back(x.as_string());
                }
            }
        }
        return out;
    }

    [[nodiscard]] inline bool contains_dotdot_escape(std::string const& norm)
    {
        return norm == ".." || norm.starts_with("../")
               || (norm.size() > 1 && norm[1] == ':') || norm.starts_with("/");
    }

    // Validates and loads the manifest. Every problem is collected.
    [[nodiscard]] inline std::optional<Manifest> load_manifest(
        std::filesystem::path const& path,
        std::vector<Problem>&        problems
    )
    {
        auto text = read_text_file(path);
        if (!text)
        {
            problems.push_back({path.string(), "cannot read the manifest"});
            return std::nullopt;
        }
        auto doc = json::parse(*text);
        if (!doc)
        {
            problems.push_back(
                {path.string(),
                 std::format(
                     "invalid JSON at byte {}: {}",
                     doc.error.offset,
                     doc.error.message
                 )}
            );
            return std::nullopt;
        }
        auto const& j = *doc.value;
        if (!j.is_object())
        {
            problems.push_back(
                {path.string(), "the manifest must be a JSON object"}
            );
            return std::nullopt;
        }
        std::size_t before = problems.size();
        auto need = [&](std::string_view k, auto pred, std::string_view what)
        {
            auto const* v = j.find(k);
            if (!v)
            {
                problems.push_back(
                    {std::string(k), "required field is missing"}
                );
            }
            else if (!pred(*v))
            {
                problems.push_back(
                    {std::string(k),
                     std::string("must be ") + std::string(what)}
                );
            }
        };
        need(
            "schema",
            [](json::Value const& v)
            {
                return v.is_int() && v.as_int() == 1;
            },
            "the integer 1"
        );
        need(
            "root",
            [](json::Value const& v)
            {
                return v.is_string();
            },
            "a string"
        );
        need(
            "profiles",
            [](json::Value const& v)
            {
                return v.is_object();
            },
            "an object"
        );
        need(
            "programs",
            [](json::Value const& v)
            {
                return v.is_array();
            },
            "an array"
        );
        for (auto const& k : j.keys())
        {
            if (k != "schema" && k != "root" && k != "profiles"
                && k != "programs" && k != "resource_users")
            {
                problems.push_back({k, "unknown manifest field"});
            }
        }
        if (problems.size() != before)
        {
            return std::nullopt;
        }

        Manifest m;
        m.manifest_path = std::filesystem::absolute(path);
        m.root          = std::filesystem::weakly_canonical(
            m.manifest_path.parent_path()
            / std::filesystem::path(j.find("root")->as_string())
        );

        for (std::size_t i = 0; i < j.find("profiles")->size(); ++i)
        {
            auto const& name = j.find("profiles")->keys()[i];
            auto const& p    = j.find("profiles")->items()[i];
            Profile     pr;
            pr.name = name;
            if (!p.is_object())
            {
                problems.push_back({"profiles." + name, "must be an object"});
                continue;
            }
            pr.dialect = str_field(p, "dialect");
            if (pr.dialect.empty())
            {
                problems.push_back(
                    {"profiles." + name + ".dialect", "required"}
                );
            }
            else if (!(pr.dialect.starts_with("cpp26")
                       || pr.dialect.starts_with("cpp29")))
            {
                problems.push_back(
                    {"profiles." + name + ".dialect",
                     "unsupported dialect '" + pr.dialect
                         + "' (expected cpp26@... or cpp29@...)"}
                );
            }
            pr.defect_reports   = str_array(p.find("defect_reports"));
            pr.extensions       = str_array(p.find("extensions"));
            pr.target           = str_field(p, "target");
            pr.contract_modes   = str_array(p.find("contract_modes"));
            pr.standard_library = str_field(p, "standard_library");
            if (auto const* mods = p.find("modules"))
            {
                if (!mods->is_object())
                {
                    problems.push_back(
                        {"profiles." + name + ".modules", "must be an object"}
                    );
                }
                else
                {
                    for (std::size_t k = 0; k < mods->size(); ++k)
                    {
                        auto const&    mv = mods->items()[k];
                        ModuleProvider mp{
                            str_field(mv, "interface"),
                            str_field(mv, "provider")
                        };
                        if (mp.interface_path.empty())
                        {
                            problems.push_back(
                                {"profiles." + name + ".modules."
                                     + mods->keys()[k],
                                 "'interface' is required"}
                            );
                        }
                        pr.modules[mods->keys()[k]] = std::move(mp);
                    }
                }
            }
            m.profiles[name] = std::move(pr);
        }

        std::set<std::string> ids;
        std::map<std::string, std::string>
            module_owner;  // "program\0module" → file, ambiguity check
        for (std::size_t pi = 0; pi < j.find("programs")->size(); ++pi)
        {
            auto const& pj = j.find("programs")->items()[pi];
            auto        at = std::format("programs[{}]", pi);
            if (!pj.is_object())
            {
                problems.push_back({at, "must be an object"});
                continue;
            }
            Program pg;
            pg.id = str_field(pj, "id");
            if (pg.id.empty())
            {
                problems.push_back({at + ".id", "required"});
            }
            else if (!ids.insert(pg.id).second)
            {
                problems.push_back(
                    {at + ".id", "duplicate program identifier '" + pg.id + "'"}
                );
            }
            auto const* units = pj.find("units");
            if (!units || !units->is_array())
            {
                problems.push_back({at + ".units", "must be an array"});
                continue;
            }
            for (std::size_t ui = 0; ui < units->size(); ++ui)
            {
                auto const& uj = units->items()[ui];
                auto        ua = std::format("{}.units[{}]", at, ui);
                if (!uj.is_object())
                {
                    problems.push_back({ua, "must be an object"});
                    continue;
                }
                ManifestUnit mu;
                mu.file        = text::normalize_path(str_field(uj, "file"));
                mu.profile     = str_field(uj, "profile");
                mu.kind        = str_field(uj, "kind");
                mu.module_name = str_field(uj, "module");
                mu.partition   = str_field(uj, "partition");
                if (mu.file.empty())
                {
                    problems.push_back({ua + ".file", "required"});
                }
                else if (contains_dotdot_escape(mu.file))
                {
                    problems.push_back(
                        {ua + ".file", "path must stay inside the root"}
                    );
                }
                if (!m.profiles.contains(mu.profile))
                {
                    problems.push_back(
                        {ua + ".profile",
                         "unknown profile '" + mu.profile + "'"}
                    );
                }
                static constexpr std::string_view kinds[] = {
                    "source",
                    "module_interface",
                    "module_partition",
                    "module_implementation"
                };
                if (std::ranges::find(kinds, mu.kind) == std::end(kinds))
                {
                    problems.push_back(
                        {ua + ".kind",
                         "must be one of source, module_interface, "
                         "module_partition, module_implementation"}
                    );
                }
                if (mu.kind != "source" && mu.module_name.empty())
                {
                    problems.push_back(
                        {ua + ".module", "required for named-module units"}
                    );
                }
                if (mu.kind == "module_partition" && mu.partition.empty())
                {
                    problems.push_back(
                        {ua + ".partition", "required for partitions"}
                    );
                }
                if (mu.kind == "module_interface")
                {
                    auto key = pg.id + '\0' + mu.module_name;
                    if (auto it = module_owner.find(key);
                        it != module_owner.end())
                    {
                        problems.push_back(
                            {ua,
                             "module '" + mu.module_name
                                 + "' has two interface providers in program '"
                                 + pg.id + "' (" + it->second + ", " + mu.file
                                 + ")"}
                        );
                    }
                    else
                    {
                        module_owner[key] = mu.file;
                    }
                }
                pg.units.push_back(std::move(mu));
            }
            m.programs.push_back(std::move(pg));
        }

        if (auto const* ru = j.find("resource_users"))
        {
            if (!ru->is_array())
            {
                problems.push_back({"resource_users", "must be an array"});
            }
            else
            {
                for (std::size_t i = 0; i < ru->size(); ++i)
                {
                    auto const&  r = ru->items()[i];
                    ResourceUser x{
                        text::normalize_path(str_field(r, "path")),
                        str_field(r, "consumer"),
                        str_field(r, "mode")
                    };
                    if (x.path.empty() || x.consumer.empty()
                        || (x.mode != "bytes" && x.mode != "unknown"))
                    {
                        problems.push_back(
                            {std::format("resource_users[{}]", i),
                             "needs path, consumer and mode (bytes|unknown)"}
                        );
                    }
                    m.resource_users.push_back(std::move(x));
                }
            }
        }
        if (problems.size() != before)
        {
            return std::nullopt;
        }
        return m;
    }

    // ───────────────────────── lint.toml (§14.2) ─────────────────────────

    struct AnalysisLimits
    {
        std::string   instances = "observed_instances";
        std::uint32_t max_paths = 16, max_targets = 8, max_contexts = 4,
                      widen_after         = 3;
        std::uint64_t max_consteval_steps = 200'000, max_events = 50'000;
    };

    struct Policy
    {
        Evidence minimum_evidence         = Evidence::Witness;
        Severity fail_on                  = Severity::Error;
        bool     require_complete         = true;
        bool     allow_inline_suppression = true;
    };

    struct Override
    {
        std::vector<std::string>        files;
        std::vector<std::string>        disable;
        std::map<std::string, Severity> rules;
        std::optional<StyleOptions>     style_dummy;  // reserved
    };

    struct Config
    {
        std::vector<std::string>        profiles{"correctness"};
        std::vector<std::string>        exclude;
        std::vector<std::string>        portable_to;
        StyleOptions                    style;
        AnalysisLimits                  analysis;
        Policy                          policy;
        std::map<std::string, Severity> rules;  // explicit levels from [rules]
        std::vector<Override>           overrides;
        ProjectFacts facts;  // [models]: library effect/lock/view models
        bool         from_file = false;
        std::string  source;  // path of lint.toml, empty for built-ins
    };

    // Rule groups of the built-in profiles (§14.2).
    [[nodiscard]] inline std::vector<std::string> profile_rules(
        std::string_view profile
    )
    {
        if (profile == "correctness")
        {
            return {
                "life.expired-view",
                "coro.lock-across-suspend",
                "contract.observable-effect",
                "flow.unsequenced-write",
                "project.odr-divergence",
                "init.invalid-read"
            };
        }
        if (profile == "lowercase-32")
        {
            return {
                "style.uppercase-id",
                "style.id-length",
                "style.line-length",
                "style.brace-line",
                "style.trailing-space"
            };
        }
        return {};
    }

    [[nodiscard]] inline bool known_profile(std::string_view p)
    {
        return p == "correctness" || p == "lowercase-32";
    }

    inline void expect_keys(
        json::Value const&                      o,
        std::string_view                        where,
        std::initializer_list<std::string_view> allowed,
        std::vector<Problem>&                   problems
    )
    {
        for (auto const& k : o.keys())
        {
            if (std::ranges::find(allowed, std::string_view(k))
                == allowed.end())
            {
                problems.push_back(
                    {std::string(where) + (where.empty() ? "" : ".") + k,
                     "unknown key"}
                );
            }
        }
    }

    // Loads a TOML document. Unknown rule ids are checked later against the
    // registry.
    [[nodiscard]] inline std::optional<Config> load_config(
        std::filesystem::path const& path,
        std::vector<Problem>&        problems
    )
    {
        auto text = read_text_file(path);
        if (!text)
        {
            problems.push_back(
                {path.string(), "cannot read the configuration"}
            );
            return std::nullopt;
        }
        auto doc = json::parse_toml(*text);
        if (!doc)
        {
            problems.push_back(
                {path.string(),
                 std::format(
                     "invalid TOML at byte {}: {}",
                     doc.error.offset,
                     doc.error.message
                 )}
            );
            return std::nullopt;
        }
        auto const& t      = *doc.value;
        auto        before = problems.size();
        Config      c;
        c.from_file = true;
        c.source    = path.string();

        expect_keys(
            t,
            "",
            {"schema",
             "profiles",
             "exclude",
             "portable_to",
             "style",
             "analysis",
             "policy",
             "rules",
             "overrides",
             "models"},
            problems
        );
        if (auto const* s = t.find("schema");
            !s || !s->is_int() || s->as_int() != 1)
        {
            problems.push_back({"schema", "must be the integer 1"});
        }
        if (auto const* v = t.find("profiles"))
        {
            c.profiles = str_array(v);
            if (c.profiles.size() != (v->is_array() ? v->size() : 0))
            {
                problems.push_back({"profiles", "must be an array of strings"});
            }
            for (auto const& p : c.profiles)
            {
                if (!known_profile(p))
                {
                    problems.push_back(
                        {"profiles", "unknown profile '" + p + "'"}
                    );
                }
            }
        }
        c.exclude     = str_array(t.find("exclude"));
        c.portable_to = str_array(t.find("portable_to"));

        auto uint_in = [&](json::Value const& o,
                           std::string_view   where,
                           std::string_view   key,
                           auto&              target,
                           std::int64_t       lo,
                           std::int64_t       hi)
        {
            auto const* v = o.find(key);
            if (!v)
            {
                return;
            }
            if (!v->is_int() || v->as_int() < lo || v->as_int() > hi)
            {
                problems.push_back(
                    {std::string(where) + "." + std::string(key),
                     std::format("must be an integer in [{}, {}]", lo, hi)}
                );
            }
            else
            {
                target = static_cast<std::remove_reference_t<decltype(target)>>(
                    v->as_int()
                );
            }
        };

        if (auto const* s = t.find("style"))
        {
            if (!s->is_object())
            {
                problems.push_back({"style", "must be a table"});
            }
            else
            {
                expect_keys(
                    *s,
                    "style",
                    {"max_identifier",
                     "max_columns",
                     "column_mode",
                     "tab_width",
                     "brace_open",
                     "brace_close"},
                    problems
                );
                uint_in(
                    *s,
                    "style",
                    "max_identifier",
                    c.style.max_identifier,
                    1,
                    4096
                );
                uint_in(
                    *s,
                    "style",
                    "max_columns",
                    c.style.max_columns,
                    1,
                    100'000
                );
                uint_in(*s, "style", "tab_width", c.style.tab_width, 1, 64);
                if (auto const* m = s->find("column_mode"))
                {
                    if (!m->is_string() || m->as_string() != "scalar-tabs")
                    {
                        problems.push_back(
                            {"style.column_mode",
                             "only \"scalar-tabs\" is defined in v1"}
                        );
                    }
                }
                if (auto const* m = s->find("brace_open"))
                {
                    if (!m->is_string()
                        || (m->as_string() != "all" && m->as_string() != "off"))
                    {
                        problems.push_back(
                            {"style.brace_open", "must be \"all\" or \"off\""}
                        );
                    }
                    else
                    {
                        c.style.brace_open = m->as_string();
                    }
                }
                if (auto const* m = s->find("brace_close"))
                {
                    if (!m->is_string()
                        || (m->as_string() != "own-line"
                            && m->as_string() != "off"))
                    {
                        problems.push_back(
                            {"style.brace_close",
                             "must be \"own-line\" or \"off\""}
                        );
                    }
                    else
                    {
                        c.style.brace_close = m->as_string();
                    }
                }
            }
        }
        if (auto const* a = t.find("analysis"))
        {
            if (!a->is_object())
            {
                problems.push_back({"analysis", "must be a table"});
            }
            else
            {
                expect_keys(
                    *a,
                    "analysis",
                    {"instances",
                     "max_paths",
                     "max_targets",
                     "max_contexts",
                     "widen_after",
                     "max_consteval_steps",
                     "max_events"},
                    problems
                );
                if (auto const* i = a->find("instances"))
                {
                    if (!i->is_string()
                        || (i->as_string() != "observed_instances"
                            && i->as_string() != "declared_only"))
                    {
                        problems.push_back(
                            {"analysis.instances",
                             "must be \"observed_instances\" or "
                             "\"declared_only\""}
                        );
                    }
                    else
                    {
                        c.analysis.instances = i->as_string();
                    }
                }
                uint_in(
                    *a,
                    "analysis",
                    "max_paths",
                    c.analysis.max_paths,
                    1,
                    1'000'000
                );
                uint_in(
                    *a,
                    "analysis",
                    "max_targets",
                    c.analysis.max_targets,
                    1,
                    1'000'000
                );
                uint_in(
                    *a,
                    "analysis",
                    "max_contexts",
                    c.analysis.max_contexts,
                    1,
                    1'000'000
                );
                uint_in(
                    *a,
                    "analysis",
                    "widen_after",
                    c.analysis.widen_after,
                    1,
                    1'000'000
                );
                uint_in(
                    *a,
                    "analysis",
                    "max_consteval_steps",
                    c.analysis.max_consteval_steps,
                    1,
                    1'000'000'000
                );
                uint_in(
                    *a,
                    "analysis",
                    "max_events",
                    c.analysis.max_events,
                    1,
                    1'000'000'000
                );
            }
        }
        if (auto const* p = t.find("policy"))
        {
            if (!p->is_object())
            {
                problems.push_back({"policy", "must be a table"});
            }
            else
            {
                expect_keys(
                    *p,
                    "policy",
                    {"minimum_evidence",
                     "fail_on",
                     "require_complete",
                     "allow_inline_suppression"},
                    problems
                );
                if (auto const* v = p->find("minimum_evidence"))
                {
                    auto e = v->is_string() ? parse_evidence(v->as_string())
                                            : std::nullopt;
                    if (!e || *e == Evidence::Fact)
                    {
                        problems.push_back(
                            {"policy.minimum_evidence",
                             "must be possible, witness or must"}
                        );
                    }
                    else
                    {
                        c.policy.minimum_evidence = *e;
                    }
                }
                if (auto const* v = p->find("fail_on"))
                {
                    auto s = v->is_string() ? parse_severity(v->as_string())
                                            : std::nullopt;
                    if (!s || *s == Severity::Off)
                    {
                        problems.push_back(
                            {"policy.fail_on", "must be note, warning or error"}
                        );
                    }
                    else
                    {
                        c.policy.fail_on = *s;
                    }
                }
                if (auto const* v = p->find("require_complete"))
                {
                    if (!v->is_bool())
                    {
                        problems.push_back(
                            {"policy.require_complete", "must be a boolean"}
                        );
                    }
                    else
                    {
                        c.policy.require_complete = v->as_bool();
                    }
                }
                if (auto const* v = p->find("allow_inline_suppression"))
                {
                    if (!v->is_bool())
                    {
                        problems.push_back(
                            {"policy.allow_inline_suppression",
                             "must be a boolean"}
                        );
                    }
                    else
                    {
                        c.policy.allow_inline_suppression = v->as_bool();
                    }
                }
            }
        }
        if (auto const* r = t.find("rules"))
        {
            if (!r->is_object())
            {
                problems.push_back({"rules", "must be a table"});
            }
            else
            {
                for (std::size_t i = 0; i < r->size(); ++i)
                {
                    auto const& v = r->items()[i];
                    auto s = v.is_string() ? parse_severity(v.as_string())
                                           : std::nullopt;
                    if (!s)
                    {
                        problems.push_back(
                            {"rules." + r->keys()[i],
                             "must be off, note, warning or error"}
                        );
                    }
                    else
                    {
                        c.rules[r->keys()[i]] = *s;
                    }
                }
            }
        }
        if (auto const* m = t.find("models"))
        {
            if (!m->is_object())
            {
                problems.push_back({"models", "must be a table"});
            }
            else
            {
                expect_keys(
                    *m,
                    "models",
                    {"observable_calls",
                     "pure_calls",
                     "lock_types",
                     "view_types",
                     "owner_types"},
                    problems
                );
                auto load =
                    [&](std::string_view key, std::set<std::string>& dst)
                {
                    auto const* v = m->find(key);
                    if (!v)
                    {
                        return;
                    }
                    if (!v->is_array())
                    {
                        problems.push_back(
                            {"models." + std::string(key),
                             "must be an array of strings"}
                        );
                        return;
                    }
                    std::set<std::string> s;
                    for (auto const& x : v->items())
                    {
                        if (!x.is_string() || x.as_string().empty())
                        {
                            problems.push_back(
                                {"models." + std::string(key),
                                 "entries must be non-empty strings"}
                            );
                            return;
                        }
                        s.insert(x.as_string());
                    }
                    dst = std::move(s);  // arrays replace as a whole (§14.3)
                };
                load("observable_calls", c.facts.effect_calls);
                load("pure_calls", c.facts.pure_calls);
                load("lock_types", c.facts.lock_types);
                load("view_types", c.facts.view_types);
                load("owner_types", c.facts.owner_types);
            }
        }
        if (auto const* o = t.find("overrides"))
        {
            if (!o->is_array())
            {
                problems.push_back({"overrides", "must be an array of tables"});
            }
            else
            {
                for (std::size_t i = 0; i < o->size(); ++i)
                {
                    auto const& ov = o->items()[i];
                    auto        at = std::format("overrides[{}]", i);
                    expect_keys(
                        ov,
                        at,
                        {"files", "disable", "rules"},
                        problems
                    );
                    Override x;
                    x.files   = str_array(ov.find("files"));
                    x.disable = str_array(ov.find("disable"));
                    if (x.files.empty())
                    {
                        problems.push_back(
                            {at + ".files", "at least one pattern is required"}
                        );
                    }
                    if (auto const* rr = ov.find("rules"))
                    {
                        if (!rr->is_object())
                        {
                            problems.push_back(
                                {at + ".rules", "must be a table"}
                            );
                        }
                        else
                        {
                            for (std::size_t k = 0; k < rr->size(); ++k)
                            {
                                auto s = rr->items()[k].is_string()
                                             ? parse_severity(
                                                   rr->items()[k].as_string()
                                               )
                                             : std::nullopt;
                                if (!s)
                                {
                                    problems.push_back(
                                        {at + ".rules." + rr->keys()[k],
                                         "must be off, note, warning or error"}
                                    );
                                }
                                else
                                {
                                    x.rules[rr->keys()[k]] = *s;
                                }
                            }
                        }
                    }
                    c.overrides.push_back(std::move(x));
                }
            }
        }
        if (problems.size() != before)
        {
            return std::nullopt;
        }
        return c;
    }

    // ───────────────────────── resolution (§14.3) ─────────────────────────

    struct CommandOverrides
    {
        std::vector<std::string> only;  // --only replaces the rule selection
        std::optional<Severity>  fail_on;
        std::optional<bool>      require_complete;
        std::optional<Evidence>  minimum_evidence;
    };

    struct Origin
    {
        std::string text;
    };

    struct Resolved
    {
        std::map<std::string, Severity>
            level;  // enabled rules → level (absent = off)
        std::map<std::string, std::string>
                     origin;  // rule → where the level came from
        StyleOptions style;
        Policy       policy;
        bool excluded = false;  // primary diagnostics suppressed by `exclude`
    };

    // Applies: built-ins → profiles → file-level → matching overrides → command
    // line.
    [[nodiscard]] inline Resolved resolve(
        Config const&           cfg,
        Registry const&         reg,
        std::string_view        file,
        CommandOverrides const& cli
    )
    {
        Resolved r;
        r.style  = cfg.style;
        r.policy = cfg.policy;

        auto set_default = [&](std::string const& id, std::string const& from)
        {
            if (auto const* rule = reg.find(id))
            {
                r.level[id]  = rule->descriptor().default_severity;
                r.origin[id] = from;
            }
        };
        for (auto const& p : cfg.profiles)
        {
            for (auto const& id : profile_rules(p))
            {
                set_default(id, "profile:" + p);
            }
        }

        for (auto const& [id, sev] : cfg.rules)
        {
            if (sev == Severity::Off)
            {
                r.level.erase(id);
                r.origin[id] = "file:rules=off";
            }
            else
            {
                r.level[id]  = sev;
                r.origin[id] = "file:rules";
            }
        }
        for (std::size_t i = 0; i < cfg.overrides.size(); ++i)
        {
            auto const& ov  = cfg.overrides[i];
            bool        hit = std::ranges::any_of(
                ov.files,
                [&](std::string const& g)
                {
                    return text::glob_match(g, file);
                }
            );
            if (!hit)
            {
                continue;
            }
            auto from = std::format("override[{}]", i);
            for (auto const& id : ov.disable)
            {
                r.level.erase(id);
                r.origin[id] = from + ":disable";
            }
            for (auto const& [id, sev] : ov.rules)
            {
                if (sev == Severity::Off)
                {
                    r.level.erase(id);
                }
                else
                {
                    r.level[id] = sev;
                }
                r.origin[id] = from + ":rules";
            }
        }
        if (!cli.only.empty())
        {
            std::map<std::string, Severity>    kept;
            std::map<std::string, std::string> origin;
            for (auto const& id : cli.only)
            {
                if (auto const* rule = reg.find(id))
                {
                    // --only replaces the selection and keeps the
                    // parameters/levels already resolved.
                    auto it  = r.level.find(id);
                    kept[id] = it != r.level.end()
                                   ? it->second
                                   : rule->descriptor().default_severity;
                    origin[id] =
                        it != r.level.end() ? r.origin[id] : "cli:--only";
                }
            }
            r.level  = std::move(kept);
            r.origin = std::move(origin);
        }
        if (cli.fail_on)
        {
            r.policy.fail_on = *cli.fail_on;
        }
        if (cli.require_complete)
        {
            r.policy.require_complete = *cli.require_complete;
        }
        if (cli.minimum_evidence)
        {
            r.policy.minimum_evidence = *cli.minimum_evidence;
        }

        r.excluded = std::ranges::any_of(
            cfg.exclude,
            [&](std::string const& g)
            {
                return text::glob_match(g, file);
            }
        );
        return r;
    }

    // Semantic checks that need the registry: unknown ids, R06 prerequisites.
    [[nodiscard]] inline std::vector<Problem> validate_against_registry(
        Config const&           cfg,
        Registry const&         reg,
        CommandOverrides const& cli
    )
    {
        std::vector<Problem> out;
        auto check = [&](std::string const& id, std::string where)
        {
            if (!reg.find(id))
            {
                out.push_back(
                    {std::move(where), "unknown rule identifier '" + id + "'"}
                );
            }
        };
        for (auto const& [id, _] : cfg.rules)
        {
            check(id, "rules." + id);
        }
        for (std::size_t i = 0; i < cfg.overrides.size(); ++i)
        {
            for (auto const& id : cfg.overrides[i].disable)
            {
                check(id, std::format("overrides[{}].disable", i));
            }
            for (auto const& [id, _] : cfg.overrides[i].rules)
            {
                check(id, std::format("overrides[{}].rules.{}", i, id));
            }
        }
        for (auto const& id : cli.only)
        {
            check(id, "--only");
        }
        // R06 requires a non-empty portable_to and an explicit opt-in (§14.2).
        auto it = cfg.rules.find("port.template-pack-index");
        bool on = it != cfg.rules.end() && it->second != Severity::Off;
        if (on && cfg.portable_to.empty())
        {
            out.push_back(
                {"rules.port.template-pack-index",
                 "requires a non-empty portable_to"}
            );
        }
        for (auto const& id : cli.only)
        {
            if (id == "port.template-pack-index" && cfg.portable_to.empty())
            {
                out.push_back(
                    {"--only",
                     "port.template-pack-index requires a non-empty "
                     "portable_to"}
                );
            }
        }
        return out;
    }
}  // namespace lunalint::config
