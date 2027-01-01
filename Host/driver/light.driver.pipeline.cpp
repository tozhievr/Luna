module light.driver;
import std;
import light.driver.blocks;
import light.driver.stdlib;
import lunalint.core;
import lunalint.text;
import lunalint.config;
import lunalint.frontend;
import lunalint.engine;

namespace light::driver
{
    namespace
    {
        namespace pg = parser::generalized;

        // LBMI v3 indexes source and resolved syntax for each provider and one
        // optional LMIR payload. Templates must remain instantiable in the
        // importing session. Only elide bodies when the entire payload can
        // be linked without duplicating definitions.
        struct BmiUnit
        {
            std::string name, text;
            std::string recipe{};
        };

        // Alias-only file modules have no declarations whose bodies, lookup
        // environment or initialization need replay. Keep source for tooling,
        // but encode each resolved builtin and its qualifiers in one byte.
        // Legacy parser records always start with a region tag (0, 1 or 2).
        constexpr std::string_view alias_magic = "LSA1";
        constexpr unsigned alias_base = unsigned(sema::Builtin::Count);
        constexpr unsigned alias_limit = 256;
        static_assert(alias_base + 3 < 64);

        template<class Visit>
        bool visit_aliases(std::string_view text, Visit visit)
        {
            auto skip = [&] {
                auto i = text.find_first_not_of(" \t\r\n");
                text.remove_prefix(std::min(i, text.size()));
            };
            auto word = [&] {
                skip();
                auto n = std::min(text.size(), text.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"));
                auto value = text.substr(0, n);
                text.remove_prefix(n);
                return value;
            };
            skip();
            if (text.empty()) return false;
            while (!text.empty())
            {
                if (word() != "export" || word() != "using") return false;
                auto name = word();
                if (name.empty() || (name.front() >= '0' && name.front() <= '9'))
                    return false;
                skip();
                if (!text.starts_with('=')) return false;
                text.remove_prefix(1);
                // Restrict this representation to unadorned type names.
                // Templates, attributes and expressions retain their syntax.
                do
                {
                    skip();
                    if (text.starts_with('*') || text.starts_with('&'))
                        text.remove_prefix(1);
                    else if (word().empty()) return false;
                    skip();
                } while (!text.starts_with(';'));
                text.remove_prefix(1);
                if (!visit(name)) return false;
                skip();
            }
            return true;
        }

        std::string alias_recipe(sema::Session const& session, auto file,
                                 std::string_view text)
        {
            auto const& unit = session.module_unit(file);
            if (!unit.implicit || !unit.imports.empty() || unit.exports.empty()) return {};
            std::string bytes(alias_magic);
            auto next = unit.exports.begin();
            bool ok = visit_aliases(text, [&](std::string_view name) {
                if (next == unit.exports.end()) return false;
                auto const& d = session.scopes().get(*next++);
                if (d.name != name || d.kind != sema::NameKind::Type || !d.type)
                    return false;
                // Prefix constructors are independent of session-local IDs.
                // The terminal builtin delimits one alias without a length.
                auto type = d.type;
                for (unsigned depth = 0; depth < alias_limit; ++depth)
                {
                    auto const& t = session.types().get(type);
                    unsigned tag;
                    switch (t.kind)
                    {
                        case sema::TypeKind::Builtin: tag = unsigned(t.builtin); break;
                        case sema::TypeKind::Pointer: tag = alias_base; break;
                        case sema::TypeKind::LReference: tag = alias_base + 1; break;
                        case sema::TypeKind::RReference: tag = alias_base + 2; break;
                        default: return false;
                    }
                    bytes.push_back(char(tag * 4 + unsigned(t.cv)));
                    if (tag < alias_base) return true;
                    type = t.element;
                }
                return false;
            });
            if (!ok || next != unit.exports.end()
                || bytes.size() - alias_magic.size() > 1'000'000) return {};
            return bytes;
        }

        sema::bmi::BmiModule read_aliases(std::string const& name, std::string_view text,
                                         std::string_view bytes)
        {
            sema::bmi::BmiModule result;
            result.name = name;
            bytes.remove_prefix(alias_magic.size());
            if (bytes.size() > 1'000'000)
                throw std::runtime_error("LBMI alias table exceeds region budget");
            // Intern suffixes so Count, Count* and Count** share one
            // underlying type. Never expand an unchecked length from disk.
            std::map<std::pair<unsigned, std::uint32_t>, std::uint32_t> ids;
            bool ok = visit_aliases(text, [&](std::string_view alias) {
                auto start = bytes;
                unsigned tag, depth = 0;
                do
                {
                    if (bytes.empty() || ++depth > alias_limit) return false;
                    tag = std::uint8_t(bytes.front()) / 4;
                    if (tag > alias_base + 2) return false;
                    bytes.remove_prefix(1);
                } while (tag >= alias_base);
                std::uint32_t index = 0;
                while (depth)
                {
                    auto code = std::uint8_t(start[--depth]);
                    tag = code / 4;
                    auto [it, inserted] = ids.try_emplace(
                        std::pair{unsigned(code), index}, std::uint32_t(result.types.size()));
                    if (inserted)
                    {
                        auto& type = result.types.emplace_back();
                        type.cv = sema::CV(code % 4);
                        if (tag < alias_base) type.builtin = sema::Builtin(tag);
                        else
                        {
                            type.element = index;
                            type.kind = tag == alias_base ? sema::bmi::BmiTypeKind::Pointer
                                : tag == alias_base + 1 ? sema::bmi::BmiTypeKind::LRef
                                                        : sema::bmi::BmiTypeKind::RRef;
                        }
                    }
                    index = it->second;
                }
                auto& sym = result.symbols.emplace_back();
                sym.name = alias;
                sym.kind = sema::bmi::BmiSymbolKind::TypeAlias;
                sym.type_index = index;
                return true;
            });
            if (!ok || !bytes.empty()) throw std::runtime_error("invalid LBMI alias table");
            return result;
        }

        std::string bmi_target(DriverOptions const& opts)
        {
            return std::format(
                "{}:{}:{}:{}:{}",
                target_platform_name(opts.platform),
                unsigned(opts.language_profile.version),
                opts.language_profile.features,
                opts.use_sysv_abi,
                opts.no_red_zone
            );
        }

        using References = std::map<std::string, std::string>;

        // Thin references are logical names, never paths from the file.
        bool sibling_name(std::string_view name)
        {
            return !name.empty() && name.size() <= 251
                && name.find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_."
                ) == std::string_view::npos;
        }

        void encode_bmi(
            DriverOptions const&        opts,
            DriverResult&               result,
            std::vector<BmiUnit> const& units,
            References const&           references,
            std::map<std::string, std::string> const& inherited,
            bool                        link
        )
        {
            auto& b     = result.output_bytes.raw();
            auto  mir   = std::move(b);
            b           = {'L', 'B', 'M', 'I', 3, 0, 0, 0};
            auto number = [&](std::uint64_t v)
            {
                for (unsigned i = 0; i < 8; ++i)
                {
                    b.push_back(std::uint8_t(v >> (8 * i)));
                }
            };
            auto field = [&](std::string_view s)
            {
                number(s.size());
                b.insert(b.end(), s.begin(), s.end());
            };
            field(bmi_target(opts));
            number(pg::derivation::schema);
            number(units.size());
            // An interface can combine source-backed templates with compiled
            // imports. Forward those original LMIR blobs independently, never
            // the merged module that also contains the source-backed bodies.
            std::size_t code_size = link ? mir.size() : 0;
            if (!inherited.empty())
            {
                code_size = 4;
                for (auto const& [digest, code] : inherited)
                    code_size += 8 + code.size();
            }
            number(code_size);
            number(references.size());
            for (auto const& [name, digest] : references)
            {
                field(name);
                field(digest);
            }
            // Directory offsets are implicit prefix sums. There are no
            // holes, aliases or overlapping sections to validate.
            std::vector<std::string> payload;
            for (auto const& u : units)
            {
                field(u.name);
                for (auto bytes : {std::string_view(u.text), std::string_view(u.recipe)})
                {
                    auto& packed = payload.emplace_back(blocks::pack(bytes));
                    number(bytes.size());
                    number(packed.size());
                }
            }
            for (auto const& bytes : payload)
                b.insert(b.end(), bytes.begin(), bytes.end());
            if (!inherited.empty())
            {
                b.insert(b.end(), {'L','M','I','S'});
                for (auto const& [digest, code] : inherited) field(code);
            }
            else if (link) b.insert(b.end(), mir.begin(), mir.end());
            std::string_view view(
                reinterpret_cast<char const*>(b.data()),
                b.size()
            );
            auto hash = lunalint::text::sha256_hex(view);
            b.insert(b.end(), hash.begin(), hash.end());
        }

        bool decode_bmi(
            std::string_view             s,
            DriverOptions const&         opts,
            std::string const&           requested,
            std::unordered_set<std::string> const& known,
            References&                    references,
            std::vector<BmiUnit>&        units,
            std::vector<std::string_view>& code
        )
        {
            bool legacy = s.starts_with(std::string_view("LBMI\2\0\0\0", 8));
            if (s.size() < 72
                || (!legacy && !s.starts_with(std::string_view("LBMI\3\0\0\0", 8)))
                || lunalint::text::sha256_hex(s.substr(0, s.size() - 64))
                       != s.substr(s.size() - 64))
            {
                return false;
            }
            s           = s.substr(8, s.size() - 72);
            auto number = [&]() -> std::uint64_t
            {
                if (s.size() < 8)
                {
                    return ~std::uint64_t{};
                }
                std::uint64_t n = 0;
                for (unsigned i = 0; i < 8; ++i)
                {
                    n |= std::uint64_t(std::uint8_t(s[i])) << (8 * i);
                }
                s.remove_prefix(8);
                return n;
            };
            auto field = [&](std::string& out, bool retain = true)
            {
                auto n = number();
                if (n > s.size())
                {
                    return false;
                }
                if (retain) out.assign(s.substr(0, n));
                s.remove_prefix(n);
                return true;
            };
            std::string target;
            if (!field(target) || target != bmi_target(opts))
            {
                return false;
            }
            if (!legacy && number() != pg::derivation::schema) return false;
            auto count = number();
            if (!count || count > 65'536)
            {
                return false;
            }
            std::unordered_set<std::string> names;
            std::uint64_t link{};
            if (legacy)
            {
                for (std::size_t i = 0; i < count; ++i)
                {
                    auto& u = units.emplace_back();
                    if (!field(u.name) || u.name.empty()
                        || !field(u.text, requested == "std" || !known.contains(u.name))
                        || !names.insert(u.name).second) return false;
                }
                link = number();
                if (link > 1 || !s.starts_with("LMIR")) return false;
            }
            else
            {
                struct Block { std::size_t raw, stored; };
                std::vector<Block> directory;
                auto mir = number();
                auto imports = number();
                if (imports > 65536) return false;
                for (std::size_t i = 0; i < imports; ++i)
                {
                    std::string name, digest;
                    if (!field(name) || !sibling_name(name) || !field(digest)
                        || digest.size() != 64 || name == requested
                        || !references.emplace(name, digest).second) return false;
                }
                std::size_t total{};
                constexpr std::size_t limit = 512u << 20;
                for (std::size_t i = 0; i < count; ++i)
                {
                    auto& u = units.emplace_back();
                    if (!field(u.name) || u.name.empty() || references.contains(u.name)
                        || !names.insert(u.name).second)
                        return false;
                    for (unsigned j = 0; j < 2; ++j)
                    {
                        auto raw = number(), stored = number();
                        if (raw > limit - total || stored > raw || raw > stored * 44)
                            return false;
                        total += raw;
                        directory.push_back({std::size_t(raw), std::size_t(stored)});
                    }
                }
                auto entry = directory.begin();
                for (auto& u : units)
                {
                    bool adopt = requested == "std" || !known.contains(u.name);
                    for (auto dest : {&u.text, &u.recipe})
                    {
                        auto [raw, stored] = *entry++;
                        if (stored > s.size()) return false;
                        if (adopt && !blocks::unpack(s.substr(0, stored), raw, *dest))
                            return false;
                        s.remove_prefix(stored);
                    }
                }
                if (s.size() != mir) return false;
                link = mir != 0;
            }
            if (!names.contains(requested)) return false;
            if (!link) return true;
            if (s.starts_with("LMIR"))
                code.push_back(s);
            else
            {
                if (!s.starts_with("LMIS")) return false;
                s.remove_prefix(4);
                if (s.empty()) return false;
                while (!s.empty())
                {
                    auto length = number();
                    if (length > s.size() || length < 4 || !s.starts_with("LMIR")
                        || code.size() >= 65536) return false;
                    code.push_back(s.substr(0, length));
                    s.remove_prefix(length);
                }
            }
            return true;
        }

        // Use parser ranges instead of scanning braces in source strings.
        std::string bmi_declarations(
            auto const&        graph,
            auto               file,
            std::string const& source,
            std::size_t&       bodies
        )
        {
            using K = ast::NodeKind;
            lunalint::frontend::DeclReader reader{graph, nullptr};
            std::vector<ast::NodeId>       stack{graph->syntax_root(file)};
            std::unordered_set<ast::NodeId, ast::NodeIdHash> seen;
            std::map<std::size_t, std::size_t>               ranges;
            while (!stack.empty())
            {
                auto id = stack.back();
                stack.pop_back();
                if (!seen.insert(id).second)
                {
                    continue;
                }
                auto kind = graph->info(id).kind;
                if (kind == K::TemplateDeclaration || kind == K::ClassSpecifier)
                {
                    continue;
                }
                for (auto const& f : graph->fields(id))
                {
                    if (f.address.field.facet != stream::Facet::Child)
                    {
                        continue;
                    }
                    auto child = f.value.template get<ast::NodeId>();
                    if (!child)
                    {
                        continue;
                    }
                    if (kind != K::FunctionDefinition)
                    {
                        stack.push_back(*child);
                        continue;
                    }
                    auto child_kind = graph->info(*child).kind;
                    if (child_kind != K::FunctionBody
                        && child_kind != K::CompoundFunctionBody
                        && child_kind != K::CompoundStatement)
                    {
                        continue;
                    }
                    auto sp = reader.range_of(*child);
                    auto fn = reader.range_of(id);
                    if (!sp || !fn || sp->range.end() <= sp->range.begin
                        || sp->range.end() > source.size()
                        || source[sp->range.end() - 1] != '}'
                        || sp->range.begin >= source.size()
                        || source[sp->range.begin] != '{'
                        || fn->range.begin >= sp->range.begin)
                    {
                        continue;
                    }
                    auto head = std::string_view(source).substr(
                        fn->range.begin,
                        sp->range.begin - fn->range.begin
                    );
                    if (head.contains("constexpr") || head.contains("consteval")
                        || head.contains("auto") || head.contains("inline")
                        || head.contains("static"))
                    {
                        continue;
                    }
                    ranges.emplace(sp->range.begin, sp->range.end());
                }
            }
            bodies += ranges.size();
            std::string result = source;
            for (auto [a, b] : std::views::reverse(ranges))
            {
                result.replace(a, b - a, ";");
            }
            return result;
        }

        std::string semantic_checks(
            pg::Forest const&             forest,
            pg::Decision const&           decision,
            std::span<pg::Evidence const> facts,
            cg::DiagLanguage              lang,
            auto const&                   snippet
        )
        {
            using E   = pg::Evidence;
            using P   = parser::cfg::Predicate;
            bool ru   = i18n::is_ru(lang);
            auto kind = [ru](P predicate) -> std::string_view
            {
                switch (predicate)
                {
                    case P::TypeName:
                        return ru ? "тип" : "type";
                    case P::TemplateName:
                        return ru ? "шаблон" : "template";
                    case P::NamespaceName:
                        return ru ? "пространство имён" : "namespace";
                    case P::ConceptName:
                        return ru ? "концепт" : "concept";
                    case P::ScopeName:
                        return ru ? "область видимости" : "scope";
                    case P::NoTypeFunction:
                        return ru ? "функция без типа возврата"
                                  : "function without return type";
                    case P::ValueName:
                        return ru ? "значение" : "value";
                    case P::TypeTemplateName:
                        return ru ? "шаблон типа" : "type template";
                    default:
                        return ru ? "условие" : "condition";
                }
            };
            auto note = std::format(
                "{} {}, {} {}, {} {}",
                std::ranges::count(facts, E::Proven),
                ru ? "подтверждено" : "proven",
                std::ranges::count(facts, E::Refuted),
                ru ? "отклонено" : "refuted",
                std::ranges::count(facts, E::Unknown),
                ru ? "не определено" : "unresolved"
            );
            auto                  conditions = forest.conditions();
            std::set<std::string> shown;
            auto                  explain = [&](std::size_t i)
            {
                if (i >= conditions.size() || i >= facts.size())
                {
                    return;
                }
                auto const& c     = conditions[i];
                auto        label = std::format(
                    "'{}' {} {}",
                    snippet(c.range, 32),
                    ru ? "как" : "as",
                    kind(c.kind)
                );
                if (shown.insert(label).second)
                {
                    auto verdict = facts[i] == E::Proven
                                       ? (ru ? "подтверждено" : "confirmed")
                                   : facts[i] == E::Refuted
                                       ? (ru ? "отклонено" : "rejected")
                                       : (ru ? "не определено" : "unresolved");
                    note += std::format("; {} {}", verdict, label);
                }
            };
            // Prioritize open questions, leaving space for a checked
            // hypothesis.
            for (auto i : decision.pending_conditions)
            {
                explain(i);
                if (shown.size() >= 2)
                {
                    break;
                }
            }
            for (std::size_t i = 0; i < facts.size() && shown.size() < 3; ++i)
            {
                if (facts[i] == E::Proven || facts[i] == E::Refuted)
                {
                    explain(i);
                }
            }
            if (!decision.ambiguous_nodes.empty())
            {
                auto const& node =
                    forest.node(decision.ambiguous_nodes.front());
                note += std::format(
                    "; {} '{}': {}",
                    ru ? "варианты разбора для" : "alternatives for",
                    snippet(node.range, 32),
                    node.count
                );
            }
            return note;
        }
    }  // namespace

    DriverResult CompilerDriver::run_unguarded_with_tracker(
        DriverOptions const&   opts,
        ExecutionPhaseTracker* tracker
    ) const
    {
        auto set_phase =
            [&](std::string_view phase, std::string_view file = {})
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
        set_phase(
            "cli",
            opts.inputs.empty() ? std::string_view{}
                                : std::string_view(opts.inputs.front().name)
        );
        using Clock         = std::chrono::steady_clock;
        auto const t_start  = Clock::now();
        auto       ms_since = [](Clock::time_point a, Clock::time_point b)
        {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };

        DriverResult result;
        result.cache_key     = compute_cache_key(opts);
        bool const use_color = (opts.color != ColorMode::Never);

        plugins::PluginRegistry plugin_reg(opts.plugin_dir);
        std::string_view const  lang_code =
            i18n::is_ru(opts.language) ? "ru" : "en";
        result.i18n_plugin_loaded = plugin_reg.load_i18n(lang_code);

        std::unordered_map<std::string, std::string>   source_cache;
        std::unordered_map<std::uint64_t, std::string> file_names;
        std::mutex                                     sink_mu;

        diagnostics::DiagnosticBrokerOptions broker_opts{};
        broker_opts.sinks.push_back(
            [&](diagnostics::DiagnosticEvent const& ev) -> bool
            {
                std::scoped_lock             lk(sink_mu);
                diagnostics::DiagnosticEvent ev_copy = ev;
                if (ev_copy.request.translation_unit_id != 0)
                {
                    if (auto fn_it = file_names.find(
                            ev_copy.request.translation_unit_id
                        );
                        fn_it != file_names.end())
                    {
                        ev_copy.request.filename = fn_it->second;
                        ev_copy.request.primary_range.filename =
                            fn_it->second;
                    }
                }
                if (ev_copy.request.filename.empty()
                    && !opts.inputs.empty())
                {
                    ev_copy.request.filename = opts.inputs.front().name;
                }
                if (ev_copy.severity == diagnostics::Severity::Warning)
                {
                    if (opts.suppress_warnings)
                    {
                        return true;
                    }
                    if (opts.warnings_as_errors)
                    {
                        ++result.error_count;
                    }
                    else
                    {
                        ++result.warning_count;
                    }
                }
                else if (ev_copy.severity != diagnostics::Severity::Note)
                {
                    ++result.error_count;
                }
                if (opts.max_errors > 0
                    && result.error_count > opts.max_errors)
                {
                    return true;
                }
                result.diagnostics_log.push_back(ev_copy);
                std::string json_ev = format_diagnostic_json(
                    ev_copy,
                    source_cache,
                    opts.language
                );
                result.json_diagnostics.push_back(json_ev);
                if (opts.hooks.on_diagnostic)
                {
                    opts.hooks.on_diagnostic(ev_copy);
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
                            ev_copy,
                            source_cache,
                            use_color,
                            opts.language
                        );
                    }
                }
                return true;
            }
        );
        auto broker = diagnostics::DiagnosticMessageBroker::Create(
            std::move(broker_opts)
        );

        auto emit_diag =
            [&](diagnostics::ErrorCode                            code,
                std::string_view                                  filename,
                std::string_view                                  arg0 = {},
                std::string_view                                  arg1 = {},
                std::string_view                                  note = {},
                std::optional<diagnostics::DiagnosticSourceRange> range =
                    std::nullopt,
                std::uint64_t comp_id = 0,
                std::uint64_t tu_id   = 0,
                std::vector<diagnostics::DiagnosticRelatedLocation>
                                                               related = {},
                std::vector<diagnostics::DiagnosticTraceFrame> trace   = {})
        {
            auto const* desc = diagnostics::FindDescriptor(code);
            if (desc == nullptr)
            {
                code = diagnostics::ErrorCode::InternalInvariantViolation;
                desc = diagnostics::FindDescriptor(code);
            }
            diagnostics::DiagnosticsEngineRequest req{};
            req.msg = diagnostics::DiagnosticEngineMessageProps::Make(
                code,
                opts.language
            );
            req.filename = std::string(filename);
            req.note     = std::string(note);
            if (desc != nullptr)
            {
                if (desc->argument_count == 0u)
                {
                    if (req.note.empty() && !arg0.empty())
                    {
                        req.note = std::string(arg0);
                    }
                }
                else if (desc->argument_count == 1u)
                {
                    std::string_view v0 =
                        !arg0.empty() ? arg0
                                      : (!req.note.empty()
                                             ? std::string_view(req.note)
                                             : std::string_view("error"));
                    req.arguments.emplace_back(v0);
                }
                else
                {
                    req.arguments.emplace_back(
                        !arg0.empty() ? arg0 : std::string_view("?")
                    );
                    std::string_view v1 =
                        !arg1.empty() ? arg1
                                      : (!req.note.empty()
                                             ? std::string_view(req.note)
                                             : std::string_view("?"));
                    req.arguments.emplace_back(v1);
                    while (req.arguments.size() < desc->argument_count)
                    {
                        req.arguments.emplace_back("?");
                    }
                }
            }
            if (range.has_value())
            {
                req.primary_range = *range;
                if (req.primary_range.filename.empty())
                {
                    req.primary_range.filename = req.filename;
                }
            }
            else
            {
                req.primary_range.filename = req.filename;
            }
            if (req.primary_range.HasOffsets())
            {
                if (req.primary_range.end < req.primary_range.begin)
                {
                    req.primary_range.end = req.primary_range.begin;
                }
                req.position = req.primary_range.begin;
            }
            req.compilation_id      = comp_id;
            req.translation_unit_id = tu_id;
            req.related             = std::move(related);
            req.trace               = std::move(trace);
            (void)broker->Delivery(std::move(req)).get();
        };

        auto emit_source_read_error =
            [&](std::string_view uname, std::string_view path_str)
        {
            std::error_code ec;
            bool const      exists = !path_str.empty()
                                     && std::filesystem::exists(
                                         std::filesystem::path(path_str),
                                         ec
                                     );
            if (!exists)
            {
                emit_diag(
                    diagnostics::ErrorCode::BuildSourceNotFound,
                    uname,
                    uname
                );
            }
            else
            {
                emit_diag(
                    diagnostics::ErrorCode::BuildSourceReadFailed,
                    uname,
                    uname,
                    "cannot read file"
                );
            }
        };

        // LunaLint runs in-process on the very session the compiler used:
        // the token stream and Sema scopes are read once, no second parse
        // (RFC-0001 §17.3).
        std::vector<lunalint::UnitView> lint_views;
        std::set<std::string>           lint_user_names;
        std::vector<std::string>        lint_unit_names;
        for (std::size_t li = 0; li < opts.inputs.size(); ++li)
        {
            auto const& iu = opts.inputs[li];
            lint_unit_names.push_back(
                iu.name.empty() ? std::format("<input-{}>", li) : iu.name
            );
            if (detail::detect_input_kind(iu) == InputKind::Cpp)
            {
                lint_user_names.insert(lint_unit_names.back());
            }
        }
        auto lint_error = [&](std::string code, std::string message)
        {
            plugins::LintFinding f{};
            f.severity = 2;
            f.rule_id  = code;
            f.message  = message;
            if (!opts.inputs.empty())
            {
                f.file = opts.inputs.front().name;
            }
            result.lint_findings.push_back(std::move(f));
            ++result.error_count;
            if (!opts.diag_stream)
            {
                return;
            }
            if (opts.diag_format == DiagFormat::Json
                || opts.diag_format == DiagFormat::Gelly)
            {
                *opts.diag_stream << std::format(
                    "{{\"severity\":\"error\",\"code\":\"{}\",\"message\":"
                    "\"{}\"}}\n",
                    code,
                    json_escape(message)
                );
            }
            else
            {
                *opts.diag_stream << "error[" << code << "]: " << message
                                  << "\n";
            }
        };
        auto run_lint = [&]()
        {
            try
            {
                // Units the compiler never reached (early failures) still
                // get textual rules.
                {
                    std::set<std::string> have;
                    for (auto const& v : lint_views)
                    {
                        have.insert(v.path);
                    }
                    for (auto const& n : lint_unit_names)
                    {
                        if (!lint_user_names.contains(n)
                            || have.contains(n))
                        {
                            continue;
                        }
                        auto it = source_cache.find(n);
                        if (it == source_cache.end())
                        {
                            continue;
                        }
                        lunalint::UnitView v;
                        v.path     = n;
                        v.unit_key = n;
                        v.dialect =
                            opts.language_profile.version
                                    == ast::LanguageVersion::Cpp29Draft
                                ? "cpp29"
                                : "cpp26";
                        v.bytes  = it->second;
                        v.sha256 = lunalint::text::sha256_hex(v.bytes);
                        v.lines  = lunalint::text::LineIndex(v.bytes);
                        lint_views.push_back(std::move(v));
                    }
                }
                for (auto& v : lint_views)
                {
                    if (!v.tokens_exact
                        || v.readiness == lunalint::Readiness::None)
                    {
                        lunalint::frontend::relex_for_lint(
                            v,
                            "the compiler stopped before this unit was "
                            "complete"
                        );
                    }
                }
                auto reg = lunalint::engine::make_registry();
                std::vector<lunalint::config::Problem> problems;
                std::string first = opts.inputs.empty()
                                        ? std::string(".")
                                        : opts.inputs.front().name;
                auto        cfg   = lunalint::engine::load_embedded_config(
                    std::filesystem::path(first),
                    opts.lint_config,
                    problems
                );
                for (auto const& p : problems)
                {
                    lint_error("lint.config", p.where + ": " + p.message);
                }
                if (!problems.empty())
                {
                    return;
                }
                std::map<std::string, std::string> original_names;
                if (!cfg.source.empty())
                {
                    auto root =
                        std::filesystem::absolute(cfg.source).parent_path();
                    for (auto& v : lint_views)
                    {
                        auto relative = std::filesystem::absolute(v.path)
                                            .lexically_normal()
                                            .lexically_relative(root);
                        if (relative.empty())
                        {
                            continue;
                        }
                        original_names.emplace(
                            relative.generic_string(),
                            v.path
                        );
                        v.path = relative.generic_string();
                    }
                }
                auto A = lunalint::engine::lint_views(
                    std::move(lint_views),
                    std::move(cfg),
                    "",
                    *reg
                );
                lint_views.clear();
                result.lint_plugin_loaded =
                    true;  // "lint ran" (field name kept for API
                           // compatibility)
                for (auto const& d : A.diagnostics)
                {
                    lint_error(
                        A.reasons.contains(lunalint::engine::Usage)
                            ? "lint.config"
                            : "lint.internal",
                        d
                    );
                }
                std::string_view const lang =
                    i18n::is_ru(opts.language) ? "ru" : "en";
                for (auto const& fd :
                     lunalint::engine::flatten(A, std::string(lang)))
                {
                    plugins::LintFinding f{};
                    f.file       = original_names.contains(fd.path)
                                       ? original_names.at(fd.path)
                                       : fd.path;
                    f.byte_begin = fd.byte_begin;
                    f.byte_end   = fd.byte_end;
                    f.rule_id    = fd.rule_id;
                    f.severity   = fd.severity;
                    f.line       = fd.line;
                    f.col        = fd.col;
                    f.end_col =
                        fd.end_line == fd.line ? fd.end_col : fd.col + 1;
                    f.message         = fd.message;
                    f.fix_title       = fd.fix_title;
                    f.fix_replacement = fd.fix_replacement;
                    if (f.severity == 2)
                    {
                        ++result.error_count;
                    }
                    else if (f.severity == 1)
                    {
                        if (opts.warnings_as_errors)
                        {
                            ++result.error_count;
                        }
                        else if (!opts.suppress_warnings)
                        {
                            ++result.warning_count;
                        }
                    }
                    if (opts.diag_stream != nullptr
                        && (f.severity == 2 || !opts.suppress_warnings))
                    {
                        char const* s = f.severity == 2   ? "error"
                                        : f.severity == 1 ? "warning"
                                                          : "note";
                        if (opts.diag_format == DiagFormat::Json
                            || opts.diag_format == DiagFormat::Gelly)
                        {
                            *opts.diag_stream << std::format(
                                "{{\"severity\":\"{}\",\"code\":\"{}\","
                                "\"message\":\"{}\",\"file\":\"{}\","
                                "\"line\":{},\"col\":{}}}\n",
                                s,
                                json_escape(f.rule_id),
                                json_escape(f.message),
                                json_escape(f.file),
                                f.line,
                                f.col
                            );
                        }
                        else
                        {
                            *opts.diag_stream << s << "[" << f.rule_id
                                              << "]: " << f.message
                                              << "\n  --> " << f.file << ":"
                                              << f.line << ":" << f.col
                                              << "\n";
                        }
                    }
                    result.lint_findings.push_back(std::move(f));
                }
            }
            catch (std::exception const& e)
            {
                lint_error("lint.internal", e.what());
            }
        };
        // Track files actually selected by resolution. Directory indexing
        // and synthetic units within an LBMI are not physical dependencies.
        std::unordered_set<std::string> loaded_paths;
        auto finalize_result = [&](bool ok) -> DriverResult
        {
            if (ok && !opts.depfile_path.empty() && !opts.output_path.empty())
            {
                for (auto const& unit : opts.inputs)
                    loaded_paths.insert(unit.name);
                std::vector<std::string_view> inputs;
                for (auto const& path : loaded_paths)
                {
                    if (!path.empty() && path.front() != '<')
                        inputs.emplace_back(path);
                }
                std::ranges::sort(inputs);
                std::string dep;
                auto append_path = [&](std::string_view path)
                {
                    for (char c : path)
                    {
                        if (c == ' ' || c == '#' || c == '\t')
                            dep += '\\';
                        if (c == '$')
                            dep += '$';
                        dep += c;
                    }
                };
                append_path(opts.output_path);
                dep += ':';
                for (auto path : inputs)
                {
                    dep += ' ';
                    append_path(path);
                }
                dep += '\n';
                if (!detail::write_file_bytes(
                        opts.depfile_path,
                        {reinterpret_cast<std::uint8_t const*>(dep.data()), dep.size()}
                    ))
                {
                    emit_diag(diagnostics::ErrorCode::BuildOutputWriteFailed,
                              opts.depfile_path, opts.depfile_path, "cannot write dependency file");
                    ok = false;
                }
            }
            (void)broker->Flush().get();
            broker->Close();
            if (opts.enable_lint)
            {
                run_lint();
            }
            result.timings.total_ms = ms_since(t_start, Clock::now());
            result.ok               = ok && result.error_count == 0;
            if (!result.output_bytes.empty())
            {
                result.output_hash =
                    fnv1a_64_bytes(result.output_bytes.view());
            }
            if (!opts.time_trace_path.empty())
            {
                std::string trace = std::format(
                    "{{\"traceEvents\":["
                    "{{\"name\":\"frontend\",\"ph\":\"X\",\"ts\":0,\"dur\":"
                    "{:.0f}}},"
                    "{{\"name\":\"lower\",\"ph\":\"X\",\"ts\":{:.0f},"
                    "\"dur\":{:.0f}}},"
                    "{{\"name\":\"opt_lto\",\"ph\":\"X\",\"ts\":{:.0f},"
                    "\"dur\":{:.0f}}},"
                    "{{\"name\":\"codegen\",\"ph\":\"X\",\"ts\":{:.0f},"
                    "\"dur\":{:.0f}}}"
                    "]}}\n",
                    result.timings.frontend_ms * 1000.0,
                    result.timings.frontend_ms * 1000.0,
                    result.timings.lower_ms * 1000.0,
                    (result.timings.frontend_ms + result.timings.lower_ms)
                        * 1000.0,
                    result.timings.opt_lto_ms * 1000.0,
                    (result.timings.frontend_ms + result.timings.lower_ms
                     + result.timings.opt_lto_ms)
                        * 1000.0,
                    result.timings.codegen_ms * 1000.0
                );
                (void)detail::write_file_bytes(
                    opts.time_trace_path,
                    std::span<std::uint8_t const>(
                        reinterpret_cast<std::uint8_t const*>(trace.data()),
                        trace.size()
                    )
                );
            }
            return result;
        };

        if (opts.inputs.empty())
        {
            emit_diag(
                diagnostics::ErrorCode::BuildInvalidConfiguration,
                "lunac",
                "no input files specified"
            );
            return finalize_result(false);
        }

        // Fast path: C++26 module dependency scanning (P1689 + Gelly JSON).
        if (opts.emit == EmitKind::DepScan)
        {
            auto const t_scan0 = Clock::now();
            for (std::size_t idx = 0; idx < opts.inputs.size(); ++idx)
            {
                auto const&       unit = opts.inputs[idx];
                std::string const uname =
                    unit.name.empty() ? std::format("<input-{}>", idx)
                                      : unit.name;
                set_phase("dep-scan", uname);
                if (opts.hooks.on_unit_start)
                {
                    opts.hooks.on_unit_start(uname);
                }
                std::string text = unit.source_text;
                if (text.empty()
                    && !detail::read_file_text(unit.name, text))
                {
                    emit_source_read_error(uname, unit.name);
                    if (opts.hooks.on_unit_done)
                    {
                        opts.hooks.on_unit_done(uname, false);
                    }
                    return finalize_result(false);
                }
                result.dep_infos.push_back(scan_module_deps(uname, text));
                ++result.units_compiled;
                if (opts.hooks.on_unit_done)
                {
                    opts.hooks.on_unit_done(uname, true);
                }
            }
            result.timings.frontend_ms = ms_since(t_scan0, Clock::now());
            result.dep_scan_json = format_dep_scan_json(result.dep_infos);
            result.output_bytes.push_bytes(
                reinterpret_cast<std::uint8_t const*>(
                    result.dep_scan_json.data()
                ),
                result.dep_scan_json.size()
            );
            if (!opts.output_path.empty()
                && !detail::write_file_bytes(
                    opts.output_path,
                    result.output_bytes.view()
                ))
            {
                emit_diag(
                    diagnostics::ErrorCode::BuildOutputWriteFailed,
                    opts.output_path,
                    opts.output_path,
                    "cannot write dep-scan file"
                );
                return finalize_result(false);
            }
            return finalize_result(true);
        }

        std::vector<std::unique_ptr<cg::Module>> lowered_modules;
        lowered_modules.reserve(opts.inputs.size());

        struct PendingCppUnit
        {
            std::string   name;
            std::string   text;
            ModuleDepInfo dep;
            std::string   implicit_module;
            std::string   recipe{};
        };

        std::vector<PendingCppUnit> cpp_units;
        std::vector<BmiUnit> bmi_units;
        std::size_t bmi_bodies = 0;
        bool bmi_link = false;
        References fingerprints, required, siblings;
        std::map<std::string, std::string> inherited;
        std::unordered_set<std::string> linked_mir;
        std::unordered_set<std::string> external_units;

        // 1a. Handle pre-built Bitcode/MIR inputs and collect C++ units.
        for (std::size_t idx = 0; idx < opts.inputs.size(); ++idx)
        {
            auto const&       unit  = opts.inputs[idx];
            InputKind const   kind  = detail::detect_input_kind(unit);
            std::string const uname = unit.name.empty()
                                          ? std::format("<input-{}>", idx)
                                          : unit.name;
            set_phase("module-discovery", uname);
            cg::Diag diag =
                cg::Diag::with_broker(*broker, opts.language, uname);

            if (kind == InputKind::Bitcode)
            {
                std::vector<std::uint8_t> bytes = unit.binary_bytes;
                if (bytes.empty()
                    && !detail::read_file_bytes(unit.name, bytes))
                {
                    emit_source_read_error(uname, unit.name);
                    return finalize_result(false);
                }
                auto mod = cg::decode_mir(bytes, &diag);
                if (!mod)
                {
                    return finalize_result(false);
                }
                lowered_modules.push_back(std::move(mod));
                ++result.units_compiled;
                continue;
            }

            std::string text = unit.source_text;
            if (text.empty() && !detail::read_file_text(unit.name, text))
            {
                emit_source_read_error(uname, unit.name);
                return finalize_result(false);
            }
            {
                std::scoped_lock lk(sink_mu);
                source_cache[uname] = text;
            }

            if (kind == InputKind::Mir)
            {
                auto const t0  = Clock::now();
                auto       mod = cg::parse_module(text, &diag);
                result.timings.frontend_ms += ms_since(t0, Clock::now());
                if (!mod)
                {
                    return finalize_result(false);
                }
                if (opts.verify_ir && !cg::verify_module(*mod, &diag))
                {
                    return finalize_result(false);
                }
                lowered_modules.push_back(std::move(mod));
                ++result.units_compiled;
                continue;
            }

            auto dep = scan_module_deps(uname, text);
            cpp_units.push_back(
                PendingCppUnit{uname, std::move(text), std::move(dep), {}}
            );
        }

        // 1b. Resolve imported modules & topologically sort C++ units into
        // one shared CompilationGraph + sema::Session.
        if (!cpp_units.empty())
        {
            auto const t_fe0 = Clock::now();

            StdlibMode eff_stdlib = opts.stdlib_mode;
            if (eff_stdlib == StdlibMode::Auto)
            {
                if (opts.os == cg::TargetOS::Windows)
                {
                    eff_stdlib = StdlibMode::Win11;
                }
                else if (opts.platform == TargetPlatform::NextOS)
                {
                    eff_stdlib = StdlibMode::NextOS;
                }
                else
                {
                    eff_stdlib = StdlibMode::CoreOnly;
                }
            }

            bool const has_module_work = std::ranges::any_of(
                cpp_units,
                [](PendingCppUnit const& u)
                {
                    return !u.dep.imports.empty()
                           || (!u.dep.provides.empty()
                               && !u.dep.is_interface
                               && !u.dep.is_partition);
                }
            );

            bool const is_whole_program_link =
                opts.emit == EmitKind::Executable
                || opts.emit == EmitKind::Flat
                || opts.emit == EmitKind::JitRun;
            std::size_t const initial_cpp_count = cpp_units.size();

            auto is_module_ext = [](std::string_view ext) noexcept
            {
                return ext == ".cppm" || ext == ".ixx" || ext == ".ccm";
            };
            auto implicit_name_from_rel =
                [](std::filesystem::path const& rel) -> std::string
            {
                std::filesystem::path no_ext = rel;
                no_ext.replace_extension();
                std::string                   g = no_ext.generic_string();
                std::vector<std::string_view> segs;
                std::size_t                   pos = 0;
                while (pos <= g.size())
                {
                    auto slash = g.find('/', pos);
                    auto len   = (slash == std::string::npos)
                                     ? (g.size() - pos)
                                     : (slash - pos);
                    if (len > 0)
                    {
                        auto sv = std::string_view(g).substr(pos, len);
                        if (sv != ".")
                        {
                            segs.push_back(sv);
                        }
                    }
                    if (slash == std::string::npos)
                    {
                        break;
                    }
                    pos = slash + 1;
                }
                if (segs.empty())
                {
                    return {};
                }
                std::string out;
                for (std::size_t i = 0; i < segs.size(); ++i)
                {
                    if (i > 0)
                    {
                        out.push_back('.');
                    }
                    out.append(segs[i]);
                }
                return out;
            };

            auto find_stdlib_root = [&]() -> std::filesystem::path
            {
                if (eff_stdlib == StdlibMode::None)
                {
                    return {};
                }
                std::filesystem::path root;
                std::error_code       ec;
                auto                  is_valid_stdlib =
                    [&](std::filesystem::path const& cand) -> bool
                {
                    return std::filesystem::exists(cand / "std.ixx", ec)
                           || std::filesystem::exists(cand / "pal.ixx", ec)
                           || (std::filesystem::exists(cand / "std", ec)
                               && std::filesystem::exists(
                                   cand / "pal",
                                   ec
                               ));
                };
                if (!opts.stdlib_dir.empty())
                {
                    std::filesystem::path cand(opts.stdlib_dir);
                    if (is_valid_stdlib(cand))
                    {
                        root = cand;
                    }
                }
                if (root.empty())
                {
                    for (auto const& sp : opts.module_search_paths)
                    {
                        std::filesystem::path cand(sp);
                        if (is_valid_stdlib(cand))
                        {
                            root = cand;
                            break;
                        }
                        if (is_valid_stdlib(cand / "stdlib"))
                        {
                            root = cand / "stdlib";
                            break;
                        }
                    }
                }
                if (root.empty())
                {
                    if (char const* env_std = std::getenv("LUNACPP_STDLIB");
                        env_std && *env_std)
                    {
                        std::filesystem::path cand(env_std);
                        if (is_valid_stdlib(cand))
                        {
                            root = cand;
                        }
                    }
                }
                if (root.empty())
                {
                    std::filesystem::path probe =
                        plugins::detail::current_exe_dir();
                    for (int up = 0; up < 8 && !probe.empty(); ++up)
                    {
                        auto cand = probe / "stdlib";
                        if (is_valid_stdlib(cand))
                        {
                            root = cand;
                            break;
                        }
                        auto parent = probe.parent_path();
                        if (parent == probe)
                        {
                            break;
                        }
                        probe = parent;
                    }
                }
                if (root.empty())
                {
                    if (char const* env_home = std::getenv("LUNACPP_HOME");
                        env_home && *env_home)
                    {
                        std::filesystem::path cand =
                            std::filesystem::path(env_home) / "stdlib";
                        if (is_valid_stdlib(cand))
                        {
                            root = cand;
                        }
                    }
                }
                if (root.empty())
                {
                    for (auto const* cand :
                         {"stdlib",
                          "../stdlib",
                          "../../stdlib",
                          "../../../stdlib",
                          "D:/lunacpp/stdlib"})
                    {
                        std::filesystem::path p(cand);
                        if (is_valid_stdlib(p))
                        {
                            root = p;
                            break;
                        }
                    }
                }
                if (!root.empty())
                {
                    auto canon =
                        std::filesystem::weakly_canonical(root, ec);
                    if (!ec && !canon.empty())
                    {
                        root = std::move(canon);
                    }
                }
                return root;
            };

            // Collect ordered search roots: explicit -fmodule-path, then
            // auto-discovered input directories, project marker roots
            // (gelly.ts / lunary.packages.json / .git), and current working
            // directory.
            std::vector<std::filesystem::path> search_roots;
            std::unordered_set<std::string>    seen_roots;
            auto add_root = [&](std::filesystem::path const& dir)
            {
                if (dir.empty())
                {
                    return;
                }
                std::error_code ec;
                if (!std::filesystem::exists(dir, ec)
                    || !std::filesystem::is_directory(dir, ec))
                {
                    return;
                }
                std::filesystem::path norm =
                    std::filesystem::weakly_canonical(dir, ec);
                std::string key =
                    (!ec ? norm : dir.lexically_normal()).generic_string();
                if (seen_roots.insert(key).second)
                {
                    search_roots.push_back(
                        !ec ? norm : dir.lexically_normal()
                    );
                }
            };
            for (auto const& sp : opts.module_search_paths)
            {
                add_root(std::filesystem::path(sp));
            }
            {
                std::error_code       ec;
                std::filesystem::path cwd =
                    std::filesystem::current_path(ec);
                for (auto const& u : cpp_units)
                {
                    if (u.name.empty() || u.name.front() == '<')
                    {
                        continue;
                    }
                    std::filesystem::path p(u.name);
                    if (p.is_relative() && !cwd.empty())
                    {
                        p = cwd / p;
                    }
                    std::filesystem::path dir = p.parent_path();
                    add_root(dir);
                    for (int up = 0; up < 12 && !dir.empty(); ++up)
                    {
                        if (std::filesystem::exists(dir / "gelly.ts", ec)
                            || std::filesystem::exists(
                                dir / "lunary.packages.json",
                                ec
                            )
                            || std::filesystem::exists(dir / ".git", ec))
                        {
                            add_root(dir);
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
                if (!cwd.empty())
                {
                    add_root(cwd);
                }
            }

            std::filesystem::path const discovered_stdlib_root =
                find_stdlib_root();

            // Assign implicit module interface names from path for any
            // `.ixx`/`.cppm`/`.ccm` inputs that omit an explicit `export
            // module ...;` declaration (no text mutation).
            for (auto& u : cpp_units)
            {
                if (!u.dep.provides.empty() || u.name.empty()
                    || u.name.front() == '<')
                {
                    continue;
                }
                std::filesystem::path upath(u.name);
                if (!is_module_ext(upath.extension().string()))
                {
                    continue;
                }
                std::error_code       ec;
                std::filesystem::path cwd =
                    std::filesystem::current_path(ec);
                std::filesystem::path abs_u =
                    (upath.is_relative() && !cwd.empty()) ? (cwd / upath)
                                                          : upath;
                abs_u = std::filesystem::weakly_canonical(abs_u, ec);
                if (ec)
                {
                    abs_u = upath.lexically_normal();
                }

                if (!discovered_stdlib_root.empty())
                {
                    std::filesystem::path rel =
                        abs_u.lexically_relative(discovered_stdlib_root);
                    std::string rel_str = rel.generic_string();
                    if (!rel_str.empty() && !rel_str.starts_with(".."))
                    {
                        u.implicit_module = implicit_name_from_rel(rel);
                    }
                }
                if (u.implicit_module.empty())
                {
                    for (auto const& r : search_roots)
                    {
                        std::filesystem::path rel =
                            abs_u.lexically_relative(r);
                        std::string rel_str = rel.generic_string();
                        if (!rel_str.empty() && !rel_str.starts_with(".."))
                        {
                            std::string imp_name =
                                implicit_name_from_rel(rel);
                            if (!imp_name.empty())
                            {
                                u.implicit_module = std::move(imp_name);
                                break;
                            }
                        }
                    }
                }
                if (u.implicit_module.empty())
                {
                    u.implicit_module = upath.stem().string();
                }
            }

            bool const allow_module_resolution =
                cpp_units.size() > 1 || has_module_work
                || !opts.module_search_paths.empty()
                || !opts.module_mappings.empty();

            if (allow_module_resolution)
            {
                auto is_cpp_impl_ext = [](std::string_view ext) noexcept
                {
                    return ext == ".cpp" || ext == ".cc" || ext == ".cxx";
                };
                auto is_ignored_scan_dir =
                    [](std::string_view name) noexcept
                {
                    return name == ".git" || name == ".build"
                           || name == "build" || name == "node_modules"
                           || name == ".vs" || name == "out";
                };
                auto expand_cpp29_interpolation = [](std::string& text)
                {
                    // C++29 named string interpolation in
                    // println/print/format calls: `println("Hello,
                    // {test}")` -> `println("Hello, {}", test)`
                    auto is_id_start = [](char c) noexcept
                    {
                        return (c >= 'a' && c <= 'z')
                               || (c >= 'A' && c <= 'Z') || c == '_';
                    };
                    auto is_id_char = [](char c) noexcept
                    {
                        return (c >= 'a' && c <= 'z')
                               || (c >= 'A' && c <= 'Z')
                               || (c >= '0' && c <= '9') || c == '_';
                    };
                    std::string out;
                    out.reserve(text.size() + 32);
                    std::size_t       i = 0;
                    std::size_t const n = text.size();
                    while (i < n)
                    {
                        // Match `println(` or `print(`
                        bool        is_call = false;
                        std::size_t kw_len  = 0;
                        if (i + 8 <= n
                            && text.compare(i, 8, "println(") == 0
                            && (i == 0 || !is_id_char(text[i - 1])))
                        {
                            is_call = true;
                            kw_len  = 8;
                        }
                        else if (
                            i + 6 <= n && text.compare(i, 6, "print(") == 0
                            && (i == 0 || !is_id_char(text[i - 1]))
                        )
                        {
                            is_call = true;
                            kw_len  = 6;
                        }
                        if (is_call)
                        {
                            std::size_t p = i + kw_len;
                            while (p < n
                                   && (text[p] == ' ' || text[p] == '\t'))
                            {
                                ++p;
                            }
                            if (p < n && text[p] == '"')
                            {
                                std::size_t s_start = p;
                                ++p;
                                std::string              new_lit = "\"";
                                std::vector<std::string> vars;
                                bool                     closed = false;
                                while (p < n)
                                {
                                    if (text[p] == '\\' && p + 1 < n)
                                    {
                                        new_lit.push_back(text[p]);
                                        new_lit.push_back(text[p + 1]);
                                        p += 2;
                                        continue;
                                    }
                                    if (text[p] == '"')
                                    {
                                        new_lit.push_back('"');
                                        ++p;
                                        closed = true;
                                        break;
                                    }
                                    if (text[p] == '{')
                                    {
                                        if (p + 1 < n && text[p + 1] == '{')
                                        {
                                            new_lit.append("{{");
                                            p += 2;
                                            continue;
                                        }
                                        std::size_t q = p + 1;
                                        if (q < n && is_id_start(text[q]))
                                        {
                                            std::size_t vs = q;
                                            while (q < n
                                                   && is_id_char(text[q]))
                                            {
                                                ++q;
                                            }
                                            if (q < n && text[q] == '}')
                                            {
                                                vars.emplace_back(
                                                    text.substr(vs, q - vs)
                                                );
                                                new_lit.append("{}");
                                                p = q + 1;
                                                continue;
                                            }
                                        }
                                    }
                                    new_lit.push_back(text[p]);
                                    ++p;
                                }
                                if (closed && !vars.empty())
                                {
                                    out.append(text.substr(i, s_start - i));
                                    out.append(new_lit);
                                    for (auto const& v : vars)
                                    {
                                        out.append(", ");
                                        out.append(v);
                                    }
                                    i = p;
                                    continue;
                                }
                            }
                        }
                        out.push_back(text[i]);
                        ++i;
                    }
                    text = std::move(out);
                };
                for (auto& u : cpp_units)
                {
                    if (!u.text.empty())
                    {
                        expand_cpp29_interpolation(u.text);
                        std::scoped_lock lk(sink_mu);
                        source_cache[u.name] = u.text;
                    }
                }

                auto normalize_stdlib_text = [](std::string& text)
                {
                    constexpr std::string_view kNeedle = "#include <new>";
                    std::size_t                pos     = 0;
                    while ((pos = text.find(kNeedle, pos))
                           != std::string::npos)
                    {
                        bool at_line_start =
                            (pos == 0 || text[pos - 1] == '\n');
                        std::size_t after = pos + kNeedle.size();
                        if (at_line_start
                            && (after == text.size() || text[after] == '\r'
                                || text[after] == '\n'))
                        {
                            constexpr std::string_view kRepl =
                                "extern \"C++\" { constexpr void* operator "
                                "new(decltype(sizeof(0)), void*) noexcept; "
                                "}";
                            text.replace(pos, kNeedle.size(), kRepl);
                            pos += kRepl.size();
                        }
                        else
                        {
                            pos += kNeedle.size();
                        }
                    }
                };

                // search_roots and implicit_module names were prepared
                // above.

                std::unordered_map<std::string, std::string> mod_files;
                std::unordered_map<std::string, std::vector<std::string>>
                                         mod_impl_files;
                std::vector<std::string> runtime_cpp_files;
                std::unordered_map<std::string, std::string> implicit_names;
                std::unordered_set<std::string>              stdlib_paths;
                std::unordered_map<std::string, ModuleDepInfo>
                                                cached_stdlib_deps;
                std::unordered_set<std::string> explicit_mapped_modules;
                std::unordered_set<std::string> seen_stdlib_scan_paths;
                bool                            has_disk_std      = false;
                bool                            has_disk_std_meta = false;

                auto index_dir =
                    [&](std::filesystem::path const& dir,
                        bool                         is_stdlib_dir,
                        detail::StdlibIndexSnapshot* snap = nullptr,
                        std::filesystem::path const* implicit_base =
                            nullptr)
                {
                    std::error_code ec;
                    if (!std::filesystem::exists(dir, ec)
                        || !std::filesystem::is_directory(dir, ec))
                    {
                        if (snap)
                        {
                            snap->dirs.push_back({dir.string(), -1});
                        }
                        return;
                    }
                    if (snap)
                    {
                        snap->dirs.push_back(
                            {dir.string(),
                             detail::path_mtime_ticks(dir, ec)}
                        );
                    }
                    std::filesystem::path const& base_dir =
                        implicit_base ? *implicit_base : dir;
                    for (auto it =
                             std::filesystem::recursive_directory_iterator(
                                 dir,
                                 std::filesystem::directory_options::
                                     skip_permission_denied,
                                 ec
                             );
                         it
                             != std::filesystem::
                                 recursive_directory_iterator()
                         && !ec;
                         it.increment(ec))
                    {
                        if (it->is_directory(ec))
                        {
                            if (is_ignored_scan_dir(
                                    it->path().filename().string()
                                ))
                            {
                                it.disable_recursion_pending();
                            }
                            else if (snap)
                            {
                                snap->dirs.push_back(
                                    {it->path().string(),
                                     detail::path_mtime_ticks(
                                         it->path(),
                                         ec
                                     )}
                                );
                            }
                            continue;
                        }
                        if (!it->is_regular_file(ec))
                        {
                            continue;
                        }
                        auto       ext    = it->path().extension().string();
                        bool const is_mod = is_module_ext(ext);
                        bool const is_cpp =
                            is_stdlib_dir && is_cpp_impl_ext(ext);
                        if (!is_mod && !is_cpp)
                        {
                            continue;
                        }
                        std::string pstr = it->path().string();
                        if (is_stdlib_dir)
                        {
                            if (!seen_stdlib_scan_paths.insert(pstr).second)
                            {
                                continue;
                            }
                            stdlib_paths.insert(pstr);
                        }
                        std::string content;
                        if (!detail::read_file_text(pstr, content))
                        {
                            continue;
                        }
                        auto dep = scan_module_deps(pstr, content);
                        if (snap)
                        {
                            std::error_code sec;
                            auto const      sz =
                                std::filesystem::file_size(it->path(), sec);
                            auto const mt =
                                detail::path_mtime_ticks(it->path(), sec);
                            snap->entries.push_back(
                                detail::StdlibIndexEntry{
                                    pstr,
                                    sec ? 0 : sz,
                                    mt,
                                    dep
                                }
                            );
                            snap->dep_by_path.try_emplace(pstr, dep);
                        }
                        if (is_cpp)
                        {
                            if (!dep.provides.empty() && !dep.is_interface
                                && !dep.is_partition)
                            {
                                mod_impl_files[dep.provides].push_back(
                                    pstr
                                );
                                if (snap)
                                {
                                    snap->mod_impl_files[dep.provides]
                                        .push_back(pstr);
                                }
                            }
                            else if (dep.provides.empty())
                            {
                                runtime_cpp_files.push_back(pstr);
                                if (snap)
                                {
                                    snap->runtime_cpp_files.push_back(pstr);
                                }
                            }
                            continue;
                        }
                        if (!dep.provides.empty()
                            && (dep.is_interface || dep.is_partition))
                        {
                            mod_files.try_emplace(dep.provides, pstr);
                            if (snap)
                            {
                                snap->mod_files.try_emplace(
                                    dep.provides,
                                    pstr
                                );
                            }
                        }
                        else if (dep.provides.empty())
                        {
                            std::filesystem::path rel =
                                it->path().lexically_relative(base_dir);
                            std::string imp_name =
                                implicit_name_from_rel(rel);
                            if (!imp_name.empty()
                                && (!is_stdlib_dir || imp_name != "std"))
                            {
                                mod_files.try_emplace(imp_name, pstr);
                                implicit_names.try_emplace(pstr, imp_name);
                                if (snap)
                                {
                                    snap->mod_files.try_emplace(
                                        imp_name,
                                        pstr
                                    );
                                    snap->implicit_names.try_emplace(
                                        pstr,
                                        imp_name
                                    );
                                }
                            }
                        }
                    }
                };

                for (auto const& mm : opts.module_mappings)
                {
                    if (!mm.module_name.empty() && !mm.bmi_path.empty())
                    {
                        mod_files.try_emplace(mm.module_name, mm.bmi_path);
                        explicit_mapped_modules.insert(mm.module_name);
                    }
                }

                bool stdlib_indexed        = false;
                auto ensure_stdlib_indexed = [&]()
                {
                    if (stdlib_indexed)
                    {
                        return;
                    }
                    stdlib_indexed = true;
                    if (eff_stdlib == StdlibMode::None)
                    {
                        return;
                    }

                    std::filesystem::path const& stdlib_root =
                        discovered_stdlib_root;
                    if (stdlib_root.empty())
                    {
                        return;
                    }
                    std::error_code ec;

                    std::string const cache_key_str = std::format(
                        "{}|{}",
                        stdlib_root.generic_string(),
                        stdlib_mode_name(eff_stdlib)
                    );
                    std::filesystem::path const disk_cache_file =
                        detail::stdlib_cache_dir()
                        / std::format(
                            "stdlib_{}.idx",
                            hex64(fnv1a_64(cache_key_str))
                        );

                    static std::mutex s_stdlib_cache_mu;
                    static std::unordered_map<
                        std::string,
                        detail::StdlibIndexSnapshot>
                        s_stdlib_mem_cache;

                    auto apply_snapshot =
                        [&](detail::StdlibIndexSnapshot const& snap)
                    {
                        has_disk_std      = snap.has_disk_std;
                        has_disk_std_meta = snap.has_disk_std_meta;
                        for (auto const& [m, p] : snap.mod_files)
                        {
                            mod_files.try_emplace(m, p);
                        }
                        for (auto const& [p, m] : snap.implicit_names)
                        {
                            implicit_names.try_emplace(p, m);
                        }
                        for (auto const& [m, vec] : snap.mod_impl_files)
                        {
                            auto& dst = mod_impl_files[m];
                            dst.insert(dst.end(), vec.begin(), vec.end());
                        }
                        runtime_cpp_files.insert(
                            runtime_cpp_files.end(),
                            snap.runtime_cpp_files.begin(),
                            snap.runtime_cpp_files.end()
                        );
                        for (auto const& p : snap.stdlib_paths)
                        {
                            stdlib_paths.insert(p);
                        }
                        for (auto const& [p, d] : snap.dep_by_path)
                        {
                            cached_stdlib_deps.try_emplace(p, d);
                        }
                    };

                    {
                        std::scoped_lock lk(s_stdlib_cache_mu);
                        if (auto it =
                                s_stdlib_mem_cache.find(cache_key_str);
                            it != s_stdlib_mem_cache.end()
                            && detail::validate_stdlib_snapshot(
                                it->second,
                                stdlib_root
                            ))
                        {
                            apply_snapshot(it->second);
                            return;
                        }
                    }

                    {
                        detail::StdlibIndexSnapshot disk_snap;
                        if (detail::load_stdlib_snapshot(
                                disk_cache_file,
                                disk_snap
                            )
                            && detail::validate_stdlib_snapshot(
                                disk_snap,
                                stdlib_root
                            ))
                        {
                            apply_snapshot(disk_snap);
                            std::scoped_lock lk(s_stdlib_cache_mu);
                            s_stdlib_mem_cache[cache_key_str] =
                                std::move(disk_snap);
                            return;
                        }
                    }

                    detail::StdlibIndexSnapshot fresh_snap;
                    fresh_snap.dirs.push_back(
                        {stdlib_root.string(),
                         detail::path_mtime_ticks(stdlib_root, ec)}
                    );

                    auto index_single_stdlib_file =
                        [&](std::filesystem::path const& fp,
                            std::string_view expected_mod) -> bool
                    {
                        std::error_code fec;
                        if (!std::filesystem::exists(fp, fec)
                            || !std::filesystem::is_regular_file(fp, fec))
                        {
                            return false;
                        }
                        std::string pstr = fp.string();
                        seen_stdlib_scan_paths.insert(pstr);
                        stdlib_paths.insert(pstr);
                        fresh_snap.stdlib_paths.insert(pstr);
                        std::string content;
                        if (!detail::read_file_text(pstr, content))
                        {
                            return false;
                        }
                        auto       dep = scan_module_deps(pstr, content);
                        auto const sz = std::filesystem::file_size(fp, fec);
                        auto const mt = detail::path_mtime_ticks(fp, fec);
                        fresh_snap.entries.push_back(
                            detail::StdlibIndexEntry{
                                pstr,
                                fec ? 0 : sz,
                                mt,
                                dep
                            }
                        );
                        fresh_snap.dep_by_path.try_emplace(pstr, dep);
                        if (!dep.provides.empty()
                            && (dep.is_interface || dep.is_partition))
                        {
                            mod_files.try_emplace(dep.provides, pstr);
                            fresh_snap.mod_files.try_emplace(
                                dep.provides,
                                pstr
                            );
                            return dep.provides == expected_mod;
                        }
                        if (dep.provides.empty() && !expected_mod.empty())
                        {
                            std::string mod_name(expected_mod);
                            mod_files.try_emplace(mod_name, pstr);
                            implicit_names.try_emplace(pstr, mod_name);
                            fresh_snap.mod_files.try_emplace(
                                mod_name,
                                pstr
                            );
                            fresh_snap.implicit_names.try_emplace(
                                pstr,
                                mod_name
                            );
                            return true;
                        }
                        return false;
                    };

                    fresh_snap.has_disk_std = index_single_stdlib_file(
                        stdlib_root / "std.ixx",
                        "std"
                    );

                    index_dir(
                        stdlib_root / "std",
                        true,
                        &fresh_snap,
                        &stdlib_root
                    );
                    (void)index_single_stdlib_file(
                        stdlib_root / "pal.ixx",
                        "pal"
                    );
                    index_dir(
                        stdlib_root / "pal",
                        true,
                        &fresh_snap,
                        &stdlib_root
                    );

                    for (auto const& e : fresh_snap.entries)
                    {
                        if (!e.dep.provides.empty()
                            && (e.dep.is_interface || e.dep.is_partition))
                        {
                            fresh_snap.mod_files.try_emplace(
                                e.dep.provides,
                                e.path
                            );
                        }
                    }
                    fresh_snap.stdlib_paths = stdlib_paths;

                    has_disk_std       = fresh_snap.has_disk_std;
                    has_disk_std_meta  = fresh_snap.has_disk_std_meta;
                    cached_stdlib_deps = fresh_snap.dep_by_path;

                    (void)detail::save_stdlib_snapshot(
                        disk_cache_file,
                        fresh_snap
                    );
                    {
                        std::scoped_lock lk(s_stdlib_cache_mu);
                        s_stdlib_mem_cache[cache_key_str] =
                            std::move(fresh_snap);
                    }
                };

                std::size_t next_user_root = 0;
                auto index_until_found = [&](std::string const& name)
                {
                    // Preserve search order and avoid scanning the entire
                    // project if a library root already provides the module.
                    while (!mod_files.contains(name)
                           && next_user_root < search_roots.size())
                    {
                        auto const& root = search_roots[next_user_root++];
                        std::error_code ec;
                        auto cache = detail::stdlib_cache_dir()
                            / std::format("modules_{}.idx",
                                hex64(fnv1a_64(root.generic_string())));
                        detail::StdlibIndexSnapshot snap;
                        if (detail::load_stdlib_snapshot(cache, snap)
                            && !snap.dirs.empty()
                            && snap.dirs.front().dir_path == root.string()
                            && detail::validate_stdlib_snapshot(snap, root))
                        {
                            for (auto const& [m, p] : snap.mod_files)
                                mod_files.try_emplace(m, p);
                            for (auto const& [p, m] : snap.implicit_names)
                                implicit_names.try_emplace(p, m);
                            continue;
                        }
                        snap = {};
                        snap.has_disk_std = std::filesystem::is_regular_file(
                            root / "std.ixx", ec);
                        index_dir(root, false, &snap);
                        (void)detail::save_stdlib_snapshot(cache, snap);
                    }
                };

                auto probe_module_in_roots_list =
                    [&](std::span<std::filesystem::path const> roots,
                        std::string_view                       imp,
                        std::string& out_path) -> bool
                {
                    if (imp.empty() || imp.find(':') != std::string::npos
                        || roots.empty())
                    {
                        return false;
                    }
                    std::vector<std::filesystem::path> rel_bases;
                    {
                        std::filesystem::path p;
                        std::size_t           pos = 0;
                        while (pos <= imp.size())
                        {
                            auto sep = imp.find_first_of("./", pos);
                            auto len = (sep == std::string_view::npos)
                                           ? (imp.size() - pos)
                                           : (sep - pos);
                            if (len > 0)
                            {
                                p /= std::string(imp.substr(pos, len));
                            }
                            if (sep == std::string_view::npos)
                            {
                                break;
                            }
                            pos = sep + 1;
                        }
                        if (!p.empty())
                        {
                            rel_bases.push_back(std::move(p));
                        }
                    }
                    {
                        std::filesystem::path p;
                        std::size_t           pos = 0;
                        while (pos <= imp.size())
                        {
                            auto sep = imp.find('/', pos);
                            auto len = (sep == std::string_view::npos)
                                           ? (imp.size() - pos)
                                           : (sep - pos);
                            if (len > 0)
                            {
                                p /= std::string(imp.substr(pos, len));
                            }
                            if (sep == std::string_view::npos)
                            {
                                break;
                            }
                            pos = sep + 1;
                        }
                        if (!p.empty())
                        {
                            rel_bases.push_back(std::move(p));
                        }
                    }
                    rel_bases.emplace_back(std::string(imp));

                    std::error_code ec;
                    for (auto const& root : roots)
                    {
                        for (auto const& base : rel_bases)
                        {
                            for (auto const* ext :
                                 {".ixx", ".cppm", ".ccm"})
                            {
                                std::filesystem::path cand = root / base;
                                cand += ext;
                                if (!std::filesystem::exists(cand, ec)
                                    || !std::filesystem::is_regular_file(
                                        cand,
                                        ec
                                    ))
                                {
                                    continue;
                                }
                                std::string pstr = cand.string();
                                std::string content;
                                if (!detail::read_file_text(pstr, content))
                                {
                                    continue;
                                }
                                auto dep = scan_module_deps(pstr, content);
                                if (!dep.provides.empty())
                                {
                                    if ((dep.is_interface
                                         || dep.is_partition)
                                        && dep.provides == imp)
                                    {
                                        out_path = std::move(pstr);
                                        return true;
                                    }
                                }
                                else
                                {
                                    out_path = std::move(pstr);
                                    return true;
                                }
                            }
                        }
                    }
                    return false;
                };

                std::vector<std::filesystem::path> explicit_search_roots;
                explicit_search_roots.reserve(
                    opts.module_search_paths.size()
                );
                for (auto const& sp : opts.module_search_paths)
                {
                    std::filesystem::path p(sp);
                    std::error_code       ec;
                    if (std::filesystem::exists(p, ec)
                        && std::filesystem::is_directory(p, ec))
                    {
                        explicit_search_roots.push_back(std::move(p));
                    }
                }

                std::unordered_set<std::string> known_providers;
                for (auto const& u : cpp_units)
                {
                    loaded_paths.insert(u.name);
                    if (!u.dep.provides.empty()
                        && (u.dep.is_interface || u.dep.is_partition))
                    {
                        known_providers.insert(u.dep.provides);
                    }
                    else if (!u.implicit_module.empty())
                    {
                        known_providers.insert(u.implicit_module);
                    }
                }

                // A module under development can share a name with an
                // installed library. Require an explicit matching declaration
                // before preferring a sibling over the installed interface.
                auto sibling_interface =
                    [](PendingCppUnit const& unit,
                       std::string const&    imp) -> std::string
                {
                    auto const& name = unit.dep.provides;
                    auto        dot  = name.rfind('.');
                    if (dot == std::string::npos || imp.rfind('.') != dot
                        || name.compare(0, dot, imp, 0, dot) != 0
                        || imp.find_first_of(":/\\") != std::string::npos)
                    {
                        return {};
                    }
                    auto dir = std::filesystem::path(unit.name).parent_path();
                    for (auto ext : {".ixx", ".cppm", ".ccm"})
                    {
                        auto file =
                            (dir / (imp.substr(dot + 1) + ext)).string();
                        std::string contents;
                        if (detail::read_file_text(file, contents))
                        {
                            auto dep = scan_module_deps(file, contents);
                            if (dep.is_interface && dep.provides == imp)
                            {
                                return file;
                            }
                        }
                    }
                    return {};
                };

                std::size_t q                     = 0;
                bool        attached_stdlib_impls = false;
                // Resolve user modules first so the std export scan includes
                // their source, regardless of the order of imports.
                std::optional<std::size_t> deferred_std;
                while (q < cpp_units.size())
                {
                    while (q < cpp_units.size() || deferred_std)
                    {
                        bool const resolve_std = q == cpp_units.size();
                        auto const unit_idx = resolve_std ? *deferred_std : q++;
                        if (resolve_std)
                            deferred_std.reset();
                        auto const imports = resolve_std
                            ? std::vector<std::string>{"std"}
                            : cpp_units[unit_idx].dep.imports;
                        std::string primary =
                            !cpp_units[unit_idx].dep.provides.empty()
                                ? cpp_units[unit_idx].dep.provides
                                : cpp_units[unit_idx].implicit_module;
                        if (auto colon = primary.find(':');
                            colon != std::string::npos)
                        {
                            primary.resize(colon);
                        }
                        for (auto const& raw_imp : imports)
                        {
                            if (raw_imp == "std.meta")
                            {
                                continue;
                            }
                            std::string imp = raw_imp;
                            if (!imp.empty() && imp.front() == ':'
                                && !primary.empty())
                            {
                                imp = primary + imp;
                            }
                            if (known_providers.contains(imp))
                            {
                                continue;
                            }

                            if (imp == "std" && !resolve_std)
                            {
                                deferred_std = unit_idx;
                                continue;
                            }
                            std::string resolved_path;

                            if (!explicit_mapped_modules.contains(imp)
                                && !stdlib_paths.contains(cpp_units[unit_idx].name)
                                && !mod_files.contains(imp))
                            {
                                auto local = sibling_interface(cpp_units[unit_idx], imp);
                                if (!local.empty())
                                {
                                    mod_files.emplace(imp, std::move(local));
                                }
                            }

                            if (imp == "std")
                            {
                                if (explicit_mapped_modules.contains(imp))
                                {
                                    if (auto fit = mod_files.find(imp);
                                        fit != mod_files.end())
                                    {
                                        resolved_path = fit->second;
                                    }
                                }
                                else if (
                                    probe_module_in_roots_list(
                                        explicit_search_roots,
                                        imp,
                                        resolved_path
                                    )
                                )
                                {
                                    mod_files.try_emplace(
                                        imp,
                                        resolved_path
                                    );
                                }
                                else if (eff_stdlib != StdlibMode::None)
                                {
                                    ensure_stdlib_indexed();
                                    if (has_disk_std)
                                    {
                                        if (auto sit = mod_files.find(imp);
                                            sit != mod_files.end())
                                        {
                                            resolved_path = sit->second;
                                        }
                                    }
                                }
                                if (resolved_path.empty())
                                {
                                    // Keep fallback to Sema synthetic
                                    // import_std.
                                    continue;
                                }
                            }
                            else
                            {
                                auto fit = mod_files.find(imp);
                                if (fit != mod_files.end())
                                {
                                    resolved_path = fit->second;
                                }
                                else if (
                                    eff_stdlib != StdlibMode::None
                                    && (imp == "pal"
                                        || imp.starts_with("pal.")
                                        || imp.starts_with("std."))
                                )
                                {
                                    ensure_stdlib_indexed();
                                    if (auto sit = mod_files.find(imp);
                                        sit != mod_files.end())
                                    {
                                        resolved_path = sit->second;
                                    }
                                }

                                if (resolved_path.empty()
                                    && probe_module_in_roots_list(
                                        search_roots,
                                        imp,
                                        resolved_path
                                    ))
                                {
                                    mod_files.try_emplace(
                                        imp,
                                        resolved_path
                                    );
                                }

                                if (resolved_path.empty())
                                {
                                    index_until_found(imp);
                                    ensure_stdlib_indexed();
                                    if (auto rit = mod_files.find(imp);
                                        rit != mod_files.end())
                                    {
                                        resolved_path = rit->second;
                                    }
                                }
                            }

                            // A platform implementation provides the same logical
                            // module as the default PAL. Never replace a user mapping.
                            if (opts.os == cg::TargetOS::Linux
                                && imp.starts_with("pal.")
                                && !imp.starts_with("pal.linux.")
                                && !explicit_mapped_modules.contains(imp)
                                && stdlib_paths.contains(resolved_path))
                            {
                                if (auto linux_mod = mod_files.find(
                                        "pal.linux." + imp.substr(4)
                                    );
                                    linux_mod != mod_files.end()
                                    && stdlib_paths.contains(linux_mod->second))
                                {
                                    resolved_path = linux_mod->second;
                                    implicit_names[resolved_path] = imp;
                                }
                            }
                            else if (
                                opts.platform == TargetPlatform::NextOS
                                && imp.starts_with("pal.")
                                && imp != "pal.nextos"
                                && !imp.starts_with("pal.nextos.")
                                && !explicit_mapped_modules.contains(imp)
                                && stdlib_paths.contains(resolved_path)
                            )
                            {
                                if (auto nextos_mod = mod_files.find(
                                        "pal.nextos." + imp.substr(4)
                                    );
                                    nextos_mod != mod_files.end()
                                    && stdlib_paths.contains(
                                        nextos_mod->second
                                    ))
                                {
                                    resolved_path = nextos_mod->second;
                                    implicit_names[resolved_path] = imp;
                                }
                            }
                            if (resolved_path.empty()
                                || loaded_paths.contains(resolved_path))
                            {
                                continue;
                            }
                            std::string text;
                            if (!detail::read_file_text(
                                    resolved_path,
                                    text
                                ))
                            {
                                continue;
                            }
                            if (text.size() >= 4 && text.starts_with("LBMI"))
                            {
                                std::vector<BmiUnit>        units;
                                std::vector<std::string_view> compiled;
                                References references;
                                if (!decode_bmi(
                                        text,
                                        opts,
                                        imp,
                                        known_providers,
                                        references,
                                        units,
                                        compiled
                                    ))
                                {
                                    emit_diag(
                                        diagnostics::ErrorCode::
                                            BuildDependencyFailed,
                                        resolved_path,
                                        resolved_path,
                                        {},
                                        "invalid or incompatible LBMI, "
                                        "rebuild the module for this target"
                                    );
                                    return finalize_result(false);
                                }
                                std::filesystem::path input(resolved_path);
                                auto directory = std::filesystem::absolute(input).parent_path().lexically_normal();
                                auto digest = text.substr(text.size() - 64);
                                fingerprints.emplace(imp, digest);
                                for (auto const& [name, hash] : references)
                                {
                                    auto [it, inserted] = required.emplace(name, hash);
                                    if (!inserted && it->second != hash)
                                    {
                                        emit_diag(diagnostics::ErrorCode::BuildDependencyFailed,
                                                  resolved_path, name, {}, "conflicting LBMI dependency");
                                        return finalize_result(false);
                                    }
                                    if (!explicit_mapped_modules.contains(name))
                                        mod_files[name] = (directory / (name + ".bmi")).string();
                                }
                                // Only files in the output directory are eligible.
                                // Foreign inputs remain self-contained when moved.
                                bool adjacent = opts.emit == EmitKind::Bmi && opts.bmi_thin
                                    && !opts.output_path.empty() && sibling_name(imp)
                                    && input.filename() == imp + ".bmi"
                                    && directory == std::filesystem::absolute(opts.output_path)
                                                        .parent_path().lexically_normal();
                                if (adjacent)
                                {
                                    // Record only edges leaving the embedded graph.
                                    // The child's own digest covers its dependencies.
                                    if (!external_units.contains(primary))
                                        siblings.emplace(imp, digest);
                                    for (auto const& unit : units)
                                        external_units.insert(unit.name);
                                }
                                // A source BMI carries the whole std graph. Select
                                // imports from its own sources, even on machines
                                // with no stdlib checkout. Never prune linked MIR.
                                if (compiled.empty() && imp == "std")
                                {
                                    std::unordered_map<std::string, std::string_view> embedded;
                                    BmiUnit* root = nullptr;
                                    for (auto& u : units)
                                    {
                                        if (u.name == imp) root = &u;
                                        else embedded.emplace(u.name, u.text);
                                    }
                                    auto dep = scan_module_deps(root->name, root->text);
                                    if (dep.provides.empty() && !dep.exported_imports.empty()
                                        && embedded.contains("std.types"))
                                    {
                                        std::vector<std::string_view> sources;
                                        std::vector<std::string> work;
                                        for (auto const& u : cpp_units)
                                        {
                                            sources.push_back(u.text);
                                            work.insert(work.end(), u.dep.imports.begin(), u.dep.imports.end());
                                        }
                                        detail::select_stdlib_imports({}, {}, sources, dep,
                                                                      root->text, embedded);
                                        work.insert(work.end(), dep.imports.begin(), dep.imports.end());
                                        std::unordered_set<std::string> keep{imp};
                                        while (!work.empty())
                                        {
                                            auto name = std::move(work.back());
                                            work.pop_back();
                                            if (!keep.insert(name).second) continue;
                                            if (auto it = embedded.find(name); it != embedded.end())
                                                for (auto& child : scan_module_deps(name, it->second).imports)
                                                    work.push_back(std::move(child));
                                        }
                                        std::erase_if(units, [&](auto const& u) {
                                            return !keep.contains(u.name);
                                        });
                                    }
                                }
                                for (auto bytes : compiled)
                                {
                                    auto key = lunalint::text::sha256_hex(bytes);
                                    if (opts.emit == EmitKind::Bmi && !adjacent)
                                        inherited.try_emplace(key, bytes);
                                    if (!linked_mir.insert(key).second) continue;
                                    auto code = cg::decode_mir({
                                        reinterpret_cast<std::uint8_t const*>(bytes.data()),
                                        bytes.size()
                                    });
                                    if (!code || !cg::verify_module(*code, nullptr))
                                    {
                                        emit_diag(diagnostics::ErrorCode::BuildDependencyFailed,
                                                  resolved_path, imp, {}, "invalid LBMI code");
                                        return finalize_result(false);
                                    }
                                    lowered_modules.push_back(std::move(code));
                                }
                                loaded_paths.insert(resolved_path);
                                for (auto& u : units)
                                {
                                    if (!known_providers.insert(u.name).second)
                                    {
                                        continue;
                                    }
                                    auto path =
                                        resolved_path + "(" + u.name + ")";
                                    auto info = scan_module_deps(path, u.text);
                                    if (!info.provides.empty()
                                        && info.provides != u.name)
                                    {
                                        emit_diag(
                                            diagnostics::ErrorCode::
                                                BuildDependencyFailed,
                                            path,
                                            path,
                                            {},
                                            "mismatched BMI provider"
                                        );
                                        return finalize_result(false);
                                    }
                                    auto implicit = info.provides.empty()
                                                        ? u.name
                                                        : std::string{};
                                    {
                                        std::scoped_lock lk(sink_mu);
                                        source_cache[path] = u.text;
                                    }
                                    cpp_units.push_back(
                                        {path,
                                         std::move(u.text),
                                         std::move(info),
                                         std::move(implicit),
                                         std::move(u.recipe)}
                                    );
                                }
                                continue;
                            }
                            if (stdlib_paths.contains(resolved_path))
                            {
                                normalize_stdlib_text(text);
                            }
                            ModuleDepInfo dep;
                            if (auto dit =
                                    cached_stdlib_deps.find(resolved_path);
                                dit != cached_stdlib_deps.end())
                            {
                                dep = dit->second;
                            }
                            else
                            {
                                dep = scan_module_deps(resolved_path, text);
                            }
                            if (imp == "std"
                                && stdlib_paths.contains(resolved_path)
                                && !explicit_mapped_modules.contains(imp))
                            {
                                if (!dep.exported_imports.empty())
                                {
                                    std::vector<std::string_view> sources;
                                    for (auto const& unit : cpp_units)
                                        if (!stdlib_paths.contains(unit.name))
                                            sources.push_back(unit.text);
                                    detail::select_stdlib_imports(
                                        mod_files, cached_stdlib_deps,
                                        sources, dep, text
                                    );
                                }
                            }
                            {
                                std::scoped_lock lk(sink_mu);
                                source_cache[resolved_path] = text;
                            }
                            loaded_paths.insert(resolved_path);
                            std::string implicit_mod;
                            if (!dep.provides.empty()
                                && (dep.is_interface || dep.is_partition))
                            {
                                known_providers.insert(dep.provides);
                            }
                            else if (dep.provides.empty())
                            {
                                // A project scan can see src/stdlib/pal/config.ixx
                                // before the library scan sees pal/config.ixx.
                                // The resolved library import defines its logical name.
                                if (stdlib_paths.contains(resolved_path))
                                {
                                    implicit_mod = imp;
                                }
                                else if (auto it =
                                        implicit_names.find(resolved_path);
                                    it != implicit_names.end())
                                {
                                    implicit_mod = it->second;
                                }
                                else
                                {
                                    implicit_mod = imp;
                                }
                                known_providers.insert(implicit_mod);
                            }
                            cpp_units.push_back(
                                PendingCppUnit{
                                    resolved_path,
                                    std::move(text),
                                    std::move(dep),
                                    std::move(implicit_mod)
                                }
                            );
                        }
                    }

                    if (!attached_stdlib_impls && is_whole_program_link
                        && stdlib_indexed)
                    {
                        attached_stdlib_impls = true;
                        auto attach_impl_cpp  = [&](std::string const& pstr)
                        {
                            if (pstr.empty() || loaded_paths.contains(pstr))
                            {
                                return;
                            }
                            std::string text;
                            if (!detail::read_file_text(pstr, text))
                            {
                                return;
                            }
                            if (stdlib_paths.contains(pstr))
                            {
                                normalize_stdlib_text(text);
                            }
                            {
                                std::scoped_lock lk(sink_mu);
                                source_cache[pstr] = text;
                            }
                            ModuleDepInfo dep;
                            if (auto dit = cached_stdlib_deps.find(pstr);
                                dit != cached_stdlib_deps.end())
                            {
                                dep = dit->second;
                            }
                            else
                            {
                                dep = scan_module_deps(pstr, text);
                            }
                            loaded_paths.insert(pstr);
                            cpp_units.push_back(
                                PendingCppUnit{
                                    pstr,
                                    std::move(text),
                                    std::move(dep),
                                    {}
                                }
                            );
                        };

                        for (auto const& prov : known_providers)
                        {
                            if (auto it = mod_impl_files.find(prov);
                                it != mod_impl_files.end())
                            {
                                for (auto const& pstr : it->second)
                                {
                                    attach_impl_cpp(pstr);
                                }
                            }
                        }

                        bool const need_winnt_rt =
                            known_providers.contains("pal.winnt.core")
                            || (opts.os == cg::TargetOS::Windows
                                && (known_providers.contains("pal")
                                    || (has_disk_std
                                        && known_providers.contains(
                                            "std"
                                        ))));
                        bool const need_nextos_rt =
                            known_providers.contains("pal.nextos")
                            || (opts.platform == TargetPlatform::NextOS
                                && (known_providers.contains("pal")
                                    || (has_disk_std
                                        && known_providers.contains(
                                            "std"
                                        ))));
                        bool const need_posix_rt =
                            known_providers.contains("pal.posix")
                            || (opts.os == cg::TargetOS::Linux
                                && (known_providers.contains("pal")
                                    || (has_disk_std
                                        && known_providers.contains(
                                            "std"
                                        ))));

                        for (auto const& pstr : runtime_cpp_files)
                        {
                            std::string norm = std::filesystem::path(pstr)
                                                   .generic_string();
                            bool const  is_winnt =
                                norm.find("/winnt/") != std::string::npos;
                            bool const is_nextos =
                                norm.find("/nextos/") != std::string::npos;
                            bool const is_posix =
                                norm.find("/posix/") != std::string::npos;
                            if ((is_winnt && need_winnt_rt)
                                || (is_nextos && need_nextos_rt)
                                || (is_posix && need_posix_rt)
                                || (!is_winnt && !is_nextos && !is_posix
                                    && (known_providers.contains("pal")
                                        || (has_disk_std
                                            && known_providers
                                                   .contains("std")))))
                            {
                                attach_impl_cpp(pstr);
                            }
                        }
                    }
                }
            }

            for (auto const& [name, digest] : required)
            {
                auto it = fingerprints.find(name);
                if (it == fingerprints.end() || it->second != digest)
                {
                    emit_diag(diagnostics::ErrorCode::BuildDependencyFailed, name, name, {},
                              "missing or stale LBMI dependency, rebuild its provider");
                    return finalize_result(false);
                }
            }

            if (opts.emit == EmitKind::CheckOnly && opts.analysis_source_limit)
            {
                auto remaining = opts.analysis_source_limit;
                for (auto const& unit : cpp_units)
                {
                    if (unit.text.size() > remaining)
                    {
                        result.analysis_deferred = true;
                        return finalize_result(false);
                    }
                    remaining -= unit.text.size();
                }
            }

            // Topological sort of cpp_units.
            std::unordered_map<std::string, std::size_t> provider_idx;
            for (std::size_t i = 0; i < cpp_units.size(); ++i)
            {
                auto const& d = cpp_units[i].dep;
                if (!d.provides.empty()
                    && (d.is_interface || d.is_partition))
                {
                    provider_idx.try_emplace(d.provides, i);
                }
                else if (!cpp_units[i].implicit_module.empty())
                {
                    provider_idx.try_emplace(
                        cpp_units[i].implicit_module,
                        i
                    );
                }
            }
            std::size_t const                     n_cpp = cpp_units.size();
            std::vector<std::vector<std::size_t>> adj(n_cpp);
            std::vector<std::size_t>              indeg(n_cpp, 0);
            for (std::size_t i = 0; i < n_cpp; ++i)
            {
                auto const& d       = cpp_units[i].dep;
                std::string primary = !d.provides.empty()
                                          ? d.provides
                                          : cpp_units[i].implicit_module;
                if (auto colon = primary.find(':');
                    colon != std::string::npos)
                {
                    primary.resize(colon);
                }
                auto add_dep = [&](std::size_t p)
                {
                    if (p != i)
                    {
                        adj[p].push_back(i);
                        ++indeg[i];
                    }
                };
                if (!d.provides.empty() && !d.is_interface
                    && !d.is_partition)
                {
                    if (auto it = provider_idx.find(d.provides);
                        it != provider_idx.end())
                    {
                        add_dep(it->second);
                    }
                }
                for (auto const& raw_imp : d.imports)
                {
                    std::string imp = raw_imp;
                    if (!imp.empty() && imp.front() == ':'
                        && !primary.empty())
                    {
                        imp = primary + imp;
                    }
                    if (auto it = provider_idx.find(imp);
                        it != provider_idx.end())
                    {
                        add_dep(it->second);
                    }
                }
            }
            std::vector<std::size_t> ready;
            for (std::size_t i = 0; i < n_cpp; ++i)
            {
                if (indeg[i] == 0)
                {
                    ready.push_back(i);
                }
            }
            std::vector<std::size_t> order;
            order.reserve(n_cpp);
            for (std::size_t qi = 0; qi < ready.size(); ++qi)
            {
                std::size_t u = ready[qi];
                order.push_back(u);
                for (std::size_t v : adj[u])
                {
                    if (--indeg[v] == 0)
                    {
                        ready.push_back(v);
                    }
                }
            }
            if (order.size() != n_cpp)
            {
                emit_diag(
                    diagnostics::ErrorCode::ModuleImportCycle,
                    cpp_units[0].name,
                    cpp_units[0].name
                );
                return finalize_result(false);
            }

            // Shared CompilationGraph + sema::Session across all sorted C++
            // units.
            stream::Limits graph_limits{};
            graph_limits.max_nodes           = 25'000'000;
            graph_limits.max_fields          = 100'000'000;
            graph_limits.max_fields_per_node = 1'048'576;
            // Bound traversal in proportion to the large translation-unit profile.
            graph_limits.max_walk = 8 * graph_limits.max_fields_per_node;
            graph_limits.max_tasks           = 8'000'000;
            graph_limits.max_dependencies    = 40'000'000;
            auto graph = std::make_shared<stream::CompilationGraph>(
                opts.language_profile,
                graph_limits
            );
            stream::FileId RayFile{};
            std::string primary_name = cpp_units[order.back()].name;
            for (auto it = order.rbegin(); it != order.rend(); ++it)
            {
                if (*it < initial_cpp_count)
                {
                    primary_name = cpp_units[*it].name;
                    break;
                }
            }
            set_phase("sema", primary_name);

            sema::Options sema_opts{};
            sema_opts.target = (opts.os == cg::TargetOS::Windows)
                                   ? sema::Target::llp64()
                                   : sema::Target::lp64();
            switch (opts.platform)
            {
                case TargetPlatform::Win11:
                    sema_opts.platform = sema::Platform::Windows;
                    break;
                case TargetPlatform::Linux:
                    sema_opts.platform = sema::Platform::Linux;
                    break;
                case TargetPlatform::NextOS:
                    sema_opts.platform = sema::Platform::NextOS;
                    break;
                case TargetPlatform::Baremetal:
                    break;
            }
            sema_opts.deliver_diagnostics = true;
            // The driver owns this graph exclusively and discards it before
            // lowering. No editor subscribes to per-expression metadata.
            sema_opts.publish_expression_facts = false;

            // Big declarations (generated tables, catalogues) need more
            // headroom than the interactive defaults.
            sema_opts.max_region_nodes           = 20'000'000;
            sema_opts.max_regions                = 1'000'000;
            sema_opts.max_types                  = 8'000'000;
            sema_opts.max_functions              = 262'144;
            sema_opts.scopes.scopes              = 1'000'000;
            sema_opts.scopes.symbols             = 4'000'000;
            sema_opts.scopes.name_bytes          = 512u << 20;
            sema_opts.computations.programs      = 131'072;
            sema_opts.computations.resident_programs = 256;
            sema_opts.computations.bitcode_bytes = 512ull * 1024 * 1024;
            sema_opts.computations.results       = 524'288;
            sema_opts.computations.plans         = 131'072;
            sema_opts.computations.facts         = 1'000'000;
            sema_opts.computations.key_cells     = 16'000'000;
            sema_opts.templates.definitions      = 100'000;
            sema_opts.templates.instances        = 1'000'000;
            sema_opts.templates.slots            = 8'000'000;
            sema_opts.templates.steps            = 100'000'000;
            sema_opts.vm.functions               = 262'144;
            sema_opts.vm.steps                   = 400'000'000;
            sema_opts.vm.instructions            = 8'000'000;
            sema_opts.vm.registers               = 1u << 20;
            // Virtual IDs are issued before liveness and register coloring.
            // Bound the batch builder by its instruction and VM budgets.
            // This sets a ceiling only. No per-function storage is reserved.
            sema_opts.lowering.registers = static_cast<std::uint32_t>(
                std::min(sema_opts.vm.registers, sema_opts.lowering.instructions)
            );
            sema_opts.vm.cells                   = 16'000'000;
            sema_opts.vm.total_cells             = 64'000'000;
            sema_opts.vm.objects                 = 4'000'000;
            sema_opts.computations.codec.bytes   = 512ull * 1024 * 1024;
            sema_opts.computations.codec.vm      = sema_opts.vm;
            sema_opts.language                   = opts.language;
            sema_opts.broker                     = broker.get();
            sema_opts.filename                   = primary_name;

            sema::Session analyze(graph, sema_opts);
            auto emit_first_sema_issue = [&](std::string_view fallback_file)
            {
                if (analyze.issues().empty())
                {
                    return;
                }
                auto const& iss     = analyze.issues().front();
                auto const  diag_ec = sema::Session::classify_failure(
                    iss.code,
                    iss.message,
                    iss.diag_code
                );
                diagnostics::DiagnosticsEngineRequest req{};
                req.msg = diagnostics::DiagnosticEngineMessageProps::Make(
                    diag_ec,
                    opts.language
                );
                sema::Session::populate_request(req, diag_ec, iss.message);
                std::string iss_file(fallback_file);
                {
                    std::scoped_lock lk(sink_mu);
                    if (auto fn_it = file_names.find(iss.span.file.slot);
                        fn_it != file_names.end())
                    {
                        iss_file = fn_it->second;
                    }
                }
                req.filename               = iss_file;
                req.primary_range.filename = iss_file;
                req.compilation_id         = graph->session();
                req.translation_unit_id    = iss.span.file.slot;
                req.primary_range.begin    = iss.span.range.begin;
                req.primary_range.end      = iss.span.range.end();
                if (req.primary_range.end < req.primary_range.begin)
                {
                    req.primary_range.end = req.primary_range.begin;
                }
                req.position = req.primary_range.HasOffsets()
                                   ? req.primary_range.begin
                                   : diagnostics::kUnknownPosition;
                for (auto const& tf : iss.trace)
                {
                    diagnostics::DiagnosticTraceFrame frame{};
                    frame.kind = diagnostics::DiagnosticTraceKind::Other;
                    frame.description = tf.message;
                    if (tf.span.valid())
                    {
                        {
                            std::scoped_lock lk(sink_mu);
                            if (auto fn_it = file_names.find(tf.span.file);
                                fn_it != file_names.end())
                            {
                                frame.range.filename = fn_it->second;
                            }
                        }
                        if (frame.range.filename.empty())
                        {
                            frame.range.filename = iss_file;
                        }
                        frame.range.begin = tf.span.begin;
                        frame.range.end   = tf.span.begin + tf.span.length;
                    }
                    else
                    {
                        frame.range.filename = iss_file;
                    }
                    req.trace.push_back(std::move(frame));
                }
                (void)broker->Delivery(std::move(req)).get();
            };

            for (std::size_t u_idx : order)
            {
                auto& cu          = cpp_units[u_idx];
                auto const& uname = cu.name;
                set_phase("parsing", uname);

                ast::SourceText     source(cu.text);
                lunalint::UnitView* lv = nullptr;
                std::optional<lunalint::frontend::TokenRecorder> lint_rec;
                if (opts.enable_lint && lint_user_names.contains(uname))
                {
                    lint_views.emplace_back();
                    lv           = &lint_views.back();
                    lv->path     = uname;
                    lv->unit_key = uname;
                    lv->dialect =
                        opts.language_profile.version
                                == ast::LanguageVersion::Cpp29Draft
                            ? "cpp29"
                            : "cpp26";
                    lv->bytes  = cu.text;
                    lv->sha256 = lunalint::text::sha256_hex(cu.text);
                    lv->lines  = lunalint::text::LineIndex(cu.text);
                    lv->valid_utf8 =
                        lunalint::text::decode_utf8(cu.text).has_value();
                    lv->readiness = lunalint::Readiness::SourceReady;
                    lint_rec.emplace(*lv);
                }
                auto file = graph->add_source(source);
                {
                    std::scoped_lock lk(sink_mu);
                    file_names[file.slot] = uname;
                }
                if (uname == primary_name)
                    RayFile = file;
                analyze.register_file_name(file, uname);
                if (!cu.implicit_module.empty())
                {
                    analyze.register_implicit_module_interface(
                        file,
                        cu.implicit_module
                    );
                }

                parser::GeneralizedParser gparser(
                    graph,
                    file,
                    {.chart                    = large_chart_limits(),
                     .evidence                 = large_evidence_limits(),
                     .max_regions              = 1'000'000,
                     .max_pending              = 65'536,
                     .max_pending_nodes        = 200'000'000,
                     .max_pending_alternatives = 400'000'000,
                     .max_tokens               = 200'000'000,
                     .stream_namespaces        = true,
                     .deliver_diagnostics      = true,
                     .language                 = opts.language,
                     .filename                 = uname,
                     .broker                   = broker.get()}
                );

                auto pinned = source.slice({0, source.size()});
                light::lexer::LexerOptions lo{};
                lo.preserve_trivia     = true;
                lo.filename            = uname;
                lo.language            = opts.language;
                lo.compilation_id      = graph->session();
                lo.translation_unit_id = file.slot;
                lo.broker              = broker.get();
                light::lexer::LightLexer lexer(
                    std::move(lo),
                    parser::generalized::SyntaxLexerProfile(
                        graph->profile()
                    )
                );

                auto emit_parser_issue = [&](parser::Issue const& pi)
                {
                    diagnostics::DiagnosticSourceRange rng{};
                    rng.filename        = uname;
                    rng.begin           = pi.span.range.begin;
                    rng.end             = pi.span.range.end();
                    std::string snippet = cu.text.substr(
                        std::min<std::size_t>(
                            pi.span.range.begin,
                            cu.text.size()
                        ),
                        std::min<std::size_t>(pi.span.range.length, 48)
                    );
                    for (char& ch : snippet)
                    {
                        if (ch == '\n' || ch == '\r')
                        {
                            ch = ' ';
                        }
                    }
                    auto        ec   = pi.code;
                    auto const* desc = diagnostics::FindDescriptor(ec);
                    if (desc == nullptr
                        || desc->default_severity
                               == diagnostics::Severity::Note)
                    {
                        ec = diagnostics::ErrorCode::ParserExpectedToken;
                    }
                    if (ec == diagnostics::ErrorCode::ParserExpectedToken)
                    {
                        emit_diag(
                            ec,
                            uname,
                            "valid syntax",
                            snippet.empty() ? std::string_view("<eof>")
                                            : std::string_view(snippet),
                            pi.detail,
                            rng,
                            graph->session(),
                            file.slot
                        );
                    }
                    else
                    {
                        emit_diag(
                            ec,
                            uname,
                            pi.detail,
                            snippet,
                            pi.detail,
                            rng,
                            graph->session(),
                            file.slot
                        );
                    }
                };

                std::size_t last_regions = gparser.stats().regions;
                ast::NodeId last_active  = gparser.active_region();
                if (!cu.recipe.empty() && !lv)
                {
                    // Only a portable re-export needs the derivation after
                    // replay. Release imported recipes as each unit finishes.
                    auto const& provider = cu.dep.provides.empty()
                        ? cu.implicit_module : cu.dep.provides;
                    std::string temporary;
                    if (opts.emit != EmitKind::Bmi || external_units.contains(provider))
                        temporary.swap(cu.recipe);
                    std::string_view remaining = temporary.empty() ? cu.recipe : temporary;
                    try
                    {
                        if (remaining.starts_with(alias_magic))
                        {
                            // Register the real file root before introducing
                            // declarations, then close it through normal EOF.
                            auto aliases = read_aliases(provider, cu.text, remaining);
                            if (analyze.advance(file, gparser).status != sema::Status::Pending)
                                throw std::runtime_error("unexpected alias parser state");
                            analyze.restore_alias_interface(file, aliases);
                            remaining = {};
                        }
                        while (!gparser.complete())
                        {
                            gparser.restore_region(remaining);
                            if (!gparser.complete())
                            {
                                auto state = analyze.advance(file, gparser).status;
                                if (state != sema::Status::Valid && state != sema::Status::Pending)
                                    break;
                            }
                        }
                    }
                    catch (std::exception const& error)
                    {
                        emit_diag(diagnostics::ErrorCode::BuildDependencyFailed, uname, uname,
                                  {}, std::string("LBMI replay failed: ") + error.what());
                        return finalize_result(false);
                    }
                }
                else
                {
                    if (opts.emit == EmitKind::Bmi) gparser.record_derivations();
                    for (auto&& token : lexer.process(pinned.view()))
                    {
                        if (lint_rec)
                        {
                            lint_rec->add(token);
                        }
                        gparser.push(token);
                        std::size_t const cur_regions = gparser.stats().regions;
                        ast::NodeId const cur_active  = gparser.active_region();
                        if (cur_regions != last_regions
                            || cur_active != last_active || gparser.failed()
                            || gparser.rejected())
                        {
                            last_regions = cur_regions;
                            last_active  = cur_active;
                            set_phase("sema", uname);
                            auto progress = analyze.advance(file, gparser);
                            set_phase("parsing", uname);
                            if (progress.status != sema::Status::Pending
                                && progress.status != sema::Status::Valid)
                            {
                                result.timings.frontend_ms +=
                                    ms_since(t_fe0, Clock::now());
                                (void)broker->Flush().get();
                                if (result.error_count == 0)
                                {
                                    if (!analyze.issues().empty())
                                    {
                                        emit_first_sema_issue(uname);
                                    }
                                    else if (gparser.issue().has_value())
                                    {
                                        emit_parser_issue(*gparser.issue());
                                    }
                                    else
                                    {
                                        emit_diag(
                                            diagnostics::ErrorCode::
                                                InternalInvariantViolation,
                                            uname,
                                            std::format(
                                                "frontend stopped with status "
                                                "{}",
                                                static_cast<unsigned>(
                                                    progress.status
                                                )
                                            ),
                                            {},
                                            {},
                                            std::nullopt,
                                            graph->session(),
                                            file.slot
                                        );
                                    }
                                }
                                return finalize_result(false);
                            }
                        }
                    }
                }
                if (gparser.failed() || gparser.rejected())
                {
                    result.timings.frontend_ms +=
                        ms_since(t_fe0, Clock::now());
                    (void)broker->Flush().get();
                    if (result.error_count == 0)
                    {
                        if (gparser.issue().has_value())
                        {
                            emit_parser_issue(*gparser.issue());
                        }
                        else
                        {
                            emit_diag(
                                diagnostics::ErrorCode::
                                    ParserExpectedDeclaration,
                                uname,
                                "parse failed",
                                {},
                                "parser rejected input",
                                std::nullopt,
                                graph->session(),
                                file.slot
                            );
                        }
                    }
                    return finalize_result(false);
                }
                {
                    set_phase("sema", uname);
                    auto final_prog = analyze.advance(file, gparser);
                    if (final_prog.status != sema::Status::Valid)
                    {
                        result.timings.frontend_ms +=
                            ms_since(t_fe0, Clock::now());
                        (void)broker->Flush().get();
                        if (result.error_count == 0)
                        {
                            if (!analyze.issues().empty())
                            {
                                emit_first_sema_issue(uname);
                            }
                            else
                            {
                                auto pend = gparser.pending();
                                if (!pend.empty())
                                {
                                    auto const& f = *pend.front().forest;
                                    auto        r = f.node(f.root()).range;
                                    diagnostics::DiagnosticSourceRange
                                        encl_rng{};
                                    encl_rng.filename = uname;
                                    encl_rng.begin    = r.begin;
                                    encl_rng.end      = r.end();

                                    auto snippet_at =
                                        [&](ast::ByteRange rng, std::size_t cap)
                                    {
                                        std::string s = cu.text.substr(
                                            std::min<std::size_t>(
                                                rng.begin,
                                                cu.text.size()
                                            ),
                                            std::min<std::size_t>(
                                                rng.length,
                                                cap
                                            )
                                        );
                                        for (char& ch : s)
                                        {
                                            if (ch == '\n' || ch == '\r')
                                            {
                                                ch = ' ';
                                            }
                                        }
                                        return s;
                                    };
                                    auto [ld, facts] = gparser.explain_pending(
                                        pend.front().anchor
                                    );
                                    auto conds = f.conditions();
                                    auto fns   = f.nodes();
                                    auto note = semantic_checks(
                                        f, ld, facts, opts.language, snippet_at
                                    );
                                    bool emitted = false;
                                    for (auto ni : ld.ambiguous_nodes)
                                    {
                                        if (ni >= fns.size())
                                        {
                                            continue;
                                        }
                                        auto const& fn = fns[ni];
                                        diagnostics::DiagnosticSourceRange
                                            pri{};
                                        pri.filename = uname;
                                        pri.begin    = fn.range.begin;
                                        pri.end      = fn.range.end();
                                        emit_diag(
                                            diagnostics::ErrorCode::
                                                ParserAmbiguousParse,
                                            uname,
                                            {},
                                            {},
                                            note,
                                            pri,
                                            graph->session(),
                                            file.slot
                                        );
                                        emitted = true;
                                        break;
                                    }
                                    if (!emitted)
                                    {
                                        for (auto ci :
                                             ld.pending_conditions)
                                        {
                                            if (ci >= conds.size())
                                            {
                                                continue;
                                            }
                                            auto const& cr =
                                                conds[ci].range;
                                            diagnostics::
                                                DiagnosticSourceRange pri{};
                                            pri.filename = uname;
                                            pri.begin    = cr.begin;
                                            pri.end      = cr.end();
                                            std::string sym =
                                                snippet_at(cr, 40);
                                            emit_diag(
                                                diagnostics::ErrorCode::
                                                    NameLookupDependentLookupFailure,
                                                uname,
                                                sym.empty()
                                                    ? std::string_view(
                                                          "<dependent>"
                                                      )
                                                    : std::string_view(sym),
                                                {},
                                                note,
                                                pri,
                                                graph->session(),
                                                file.slot
                                            );
                                            emitted = true;
                                            break;
                                        }
                                    }
                                    if (!emitted)
                                    {
                                        emit_diag(
                                            diagnostics::ErrorCode::
                                                InternalInvariantViolation,
                                            uname,
                                            std::format(
                                                "semantic analysis "
                                                "incomplete at '{}'",
                                                snippet_at(r, 48)
                                            ),
                                            {},
                                            note,
                                            encl_rng,
                                            graph->session(),
                                            file.slot
                                        );
                                    }
                                }
                                else
                                {
                                    emit_diag(
                                        diagnostics::ErrorCode::
                                            InternalInvariantViolation,
                                        uname,
                                        std::format(
                                            "semantic analysis incomplete "
                                            "(status {})",
                                            static_cast<unsigned>(
                                                final_prog.status
                                            )
                                        ),
                                        {},
                                        {},
                                        std::nullopt,
                                        graph->session(),
                                        file.slot
                                    );
                                }
                            }
                        }
                        return finalize_result(false);
                    }
                }
                if (lv)
                {
                    try
                    {
                        lint_rec->finish();
                        lv->readiness = lunalint::Readiness::UnitReady;
                        lv->semantic_status = "status:0";
                        lv->decls =
                            lunalint::frontend::DeclReader{graph, &analyze}
                                .collect_declarations(file, *lv);
                        lv->syntax =
                            lunalint::frontend::DeclReader{graph, &analyze}
                                .build_syntax(file, *lv);
                    }
                    catch (std::exception const& e)
                    {
                        lv->decls = lunalint::
                            Answer<std::vector<lunalint::DeclFact>>::failed(
                                lunalint::GapReason::Recovery,
                                e.what()
                            );
                    }
                }
                if (opts.emit == EmitKind::Bmi)
                {
                    if (cu.recipe.empty() && !cu.implicit_module.empty()
                        && !external_units.contains(cu.implicit_module))
                        cu.recipe = alias_recipe(analyze, file, cu.text);
                    if (cu.recipe.empty()) cu.recipe = gparser.derivations();
                    if (!siblings.empty())
                    {
                        ++result.units_compiled;
                        continue;
                    }
                    auto name = cu.dep.provides.empty() ? cu.implicit_module
                                                        : cu.dep.provides;
                    if (!name.empty()
                        && (cu.dep.is_interface || cu.dep.is_partition
                            || !cu.implicit_module.empty()))
                    {
                        bmi_units.push_back(
                            {name,
                             bmi_declarations(graph, file, cu.text, bmi_bodies)}
                        );
                    }
                }
                ++result.units_compiled;
            }

            cg::Diag lower_diag =
                cg::Diag::with_broker(*broker, opts.language, primary_name);
            set_phase("sema", primary_name);
            auto const fin = analyze.finalize();
            result.timings.frontend_ms += ms_since(t_fe0, Clock::now());
            if (fin != sema::Status::Valid || !analyze.codegen_ready())
            {
                (void)broker->Flush().get();
                if (result.error_count == 0)
                {
                    if (!analyze.issues().empty())
                    {
                        emit_first_sema_issue(primary_name);
                    }
                    else
                    {
                        emit_diag(
                            diagnostics::ErrorCode::
                                InternalInvariantViolation,
                            primary_name,
                            std::format(
                                "semantic finalization failed for '{}' "
                                "(status={}, codegen_ready={})",
                                primary_name,
                                static_cast<unsigned>(fin),
                                analyze.codegen_ready() ? 1 : 0
                            )
                        );
                    }
                }
                return finalize_result(false);
            }

            if (opts.ray_exports)
            {
                auto Text = analyze.RayInterface(RayFile);
                if (Text.empty() || opts.output_path.empty())
                {
                    emit_diag(diagnostics::ErrorCode::BuildInvalidConfiguration,
                              primary_name, "expected a [[nextos_ray_export]] Ray value class with runtime methods and scalar members");
                    return finalize_result(false);
                }
                auto Path = opts.output_path + ".raymeta";
                if (!detail::write_file_bytes(Path, {
                        reinterpret_cast<std::uint8_t const*>(Text.data()), Text.size()}))
                {
                    emit_diag(diagnostics::ErrorCode::BuildOutputWriteFailed,
                              Path, Path, "cannot write Ray interface");
                    return finalize_result(false);
                }
            }

            // Editor analysis ends after semantic checks. It must not build
            // a second machine-code representation of a valid document.
            if (opts.emit == EmitKind::CheckOnly)
            {
                return finalize_result(true);
            }

            // All diagnostics, syntax exports and Ray metadata are complete.
            // MIR uses the VM, types and symbols, never the parser graph.
            analyze.release_syntax_for_lowering();
            graph.reset();

            // Lower merged Sema VM -> MIR.
            set_phase("lowering", primary_name);
            auto const t_lo0 = Clock::now();
            auto       mod =
                lower_sema_to_mir(analyze, &result.lowering, &lower_diag);
            result.timings.lower_ms += ms_since(t_lo0, Clock::now());
            if (!mod)
            {
                return finalize_result(false);
            }
            if (opts.verify_ir && !cg::verify_module(*mod, &lower_diag))
            {
                return finalize_result(false);
            }
            if (opts.emit == EmitKind::Bmi)
            {
                bmi_link = lowered_modules.empty() && bmi_bodies
                           && bmi_bodies == mod->funcs.size()
                           && mod->data.empty()
                           && bmi_units.size() == cpp_units.size();
                if (!bmi_link)
                {
                    bmi_units.clear();
                    for (auto& u : cpp_units)
                    {
                        auto name = u.dep.provides.empty() ? u.implicit_module
                                                           : u.dep.provides;
                        if (!name.empty() && !external_units.contains(name)
                            && (u.dep.is_interface || u.dep.is_partition
                                || !u.implicit_module.empty()))
                        {
                            bmi_units.push_back({std::move(name), std::move(u.text),
                                                 std::move(u.recipe)});
                        }
                    }
                }
            }
            lowered_modules.push_back(std::move(mod));
        }

        if (opts.emit == EmitKind::CheckOnly)
        {
            return finalize_result(true);
        }

        set_phase("codegen");
        auto diag = cg::Diag::with_broker(*broker, opts.language, "luna");
        // Source-backed modules need no MIR payload after verification.
        if (opts.emit == EmitKind::Bmi && !bmi_link && lowered_modules.size() == 1
            && !bmi_units.empty())
        {
            result.output_bytes.raw().clear();
        }
        else if (!generate_output(opts, result, lowered_modules, diag, tracker))
            return finalize_result(false);

        if (opts.emit == EmitKind::Bmi)
        {
            encode_bmi(opts, result, bmi_units, siblings, inherited, bmi_link);
        }

        if (opts.emit != EmitKind::JitRun)
        {
            result.code_size = result.output_bytes.size();
            // Ninja restat stops the rebuild at an unchanged interface.
            // Bound the read by the new size, even for a stale output file.
            auto unchanged_interface = [&]
            {
                if (opts.emit != EmitKind::Bmi || opts.depfile_path.empty())
                    return false;
                std::error_code ec;
                auto size = std::filesystem::file_size(opts.output_path, ec);
                if (ec || size != result.code_size)
                    return false;
                std::ifstream input(opts.output_path, std::ios::binary);
                std::array<char, 16384> chunk;
                auto bytes = result.output_bytes.view();
                while (!bytes.empty())
                {
                    auto n = std::min(bytes.size(), chunk.size());
                    if (!input.read(chunk.data(), static_cast<std::streamsize>(n))
                        || std::memcmp(chunk.data(), bytes.data(), n) != 0)
                        return false;
                    bytes = bytes.subspan(n);
                }
                return input && input.peek() == std::char_traits<char>::eof() && !input.bad();
            };
            if (!opts.output_path.empty() && !unchanged_interface()
                && !detail::write_file_bytes(opts.output_path, result.output_bytes.view()))
            {
                emit_diag(diagnostics::ErrorCode::BuildOutputWriteFailed,
                          opts.output_path, opts.output_path, "cannot write output file");
                return finalize_result(false);
            }
            if (opts.emit == EmitKind::Executable && opts.os == cg::TargetOS::Linux
                && !opts.output_path.empty())
            {
                namespace fs = std::filesystem;
                std::error_code ec;
                fs::permissions(opts.output_path, fs::perms::owner_exec, fs::perm_options::add, ec);
                if (ec)
                {
                    emit_diag(diagnostics::ErrorCode::BuildOutputWriteFailed,
                              opts.output_path, opts.output_path, ec.message());
                    return finalize_result(false);
                }
            }
        }
        return finalize_result(true);
    }
}  // namespace light::driver
