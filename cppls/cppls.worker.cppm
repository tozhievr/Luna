// RFC-0001 §5.1: analysis worker. Runs the compiler frontend as a library
// (import light.driver) inside an isolated process, so a hang or crash in
// Sema/constexpr never takes the LS session down (G7).
//
// Results are memoized in a query Db keyed by document content: re-asking for
// unchanged text is a memo hit (RFC 6.1), identical diagnostics after an edit
// trigger early cutoff.
export module cppls.worker;

import std;
import light.driver;
import cppls.query;
import cppls.ipc;
import cppls.pal;
import cppls.nav;
import cppls.skeleton;
import cppls.text;

export namespace cppls::worker
{

    namespace drv = light::driver;

    struct DiagList
    {
        std::vector<ipc::Diag> items;

        [[nodiscard]] std::uint64_t content_hash() const
        {
            return query::hash_of(items);
        }
    };

    struct Options
    {
        bool lint       = false;
        bool test_hooks = false;  // --test-hooks: enables hang/crash simulation
                                  // for kill/restart tests
    };

    class Worker
    {
      public:

        explicit Worker(Options o)
            : opts_(o)
        {}

        // Serves requests until Quit or EOF. Returns the process exit code.
        int serve(std::istream& in, std::ostream& out)
        {
            auto read_exact = [&](std::span<std::byte> b)
            {
                in.read(
                    reinterpret_cast<char*>(b.data()),
                    static_cast<std::streamsize>(b.size())
                );
                return static_cast<std::size_t>(in.gcount()) == b.size();
            };
            auto send = [&](std::vector<std::byte> const& f)
            {
                out.write(
                    reinterpret_cast<char const*>(f.data()),
                    static_cast<std::streamsize>(f.size())
                );
                out.flush();
            };
            while (auto fr = ipc::read_frame(read_exact))
            {
                auto& [type, payload] = *fr;
                switch (type)
                {
                    case ipc::Type::Quit:
                        return 0;
                    case ipc::Type::Ping:
                        send(ipc::encode_simple(ipc::Type::Pong));
                        break;
                    case ipc::Type::Analyze:
                    {
                        auto req = ipc::AnalyzeRequest::decode(payload);
                        if (!req)
                        {
                            send(
                                ipc::encode_error(
                                    0,
                                    "malformed Analyze request"
                                )
                            );
                            break;
                        }
                        try
                        {
                            send(analyze(*req).encode());
                        }
                        catch (query::Cancelled const&)
                        {
                            send(ipc::encode_error(req->id, "cancelled"));
                        }
                        catch (std::exception const& e)
                        {
                            send(ipc::encode_error(req->id, e.what()));
                        }
                        catch (...)
                        {
                            send(
                                ipc::encode_error(
                                    req->id,
                                    "unknown analysis failure"
                                )
                            );
                        }
                        break;
                    }
                    case ipc::Type::Navigate:
                    {
                        auto req = ipc::NavRequest::decode(payload);
                        if (!req)
                        {
                            send(
                                ipc::encode_error(
                                    0,
                                    "malformed Navigate request"
                                )
                            );
                            break;
                        }
                        try
                        {
                            send(navigate(*req).encode());
                        }
                        catch (std::exception const& e)
                        {
                            send(ipc::encode_error(req->id, e.what()));
                        }
                        catch (...)
                        {
                            send(
                                ipc::encode_error(
                                    req->id,
                                    "unknown navigation failure"
                                )
                            );
                        }
                        break;
                    }
                    default:
                        send(ipc::encode_error(0, "unexpected frame type"));
                        break;
                }
            }
            return 0;
        }

      private:

        [[nodiscard]] static std::string options_blob(
            ipc::AnalyzeRequest const& r
        )
        {
            std::string s =
                std::format("ru={};mode={}", r.russian ? 1 : 0, r.mode);
            s += std::format(";memory={};cpp29={}", r.memory_mb, r.cpp29);
            s += ";stdlib=" + r.stdlib_dir;
            for (auto const& p : r.module_paths)
            {
                s += ';';
                s += p;
            }
            return s;
        }

        ipc::NavResponse navigate(ipc::NavRequest const& req)
        {
            if (opts_.test_hooks && req.text.starts_with("//!cppls-test:hang"))
            {
                for (;;)
                {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                }
            }
            auto       t0 = std::chrono::steady_clock::now();
            nav::Query q;
            q.uri       = req.uri;
            q.text      = req.text;
            q.version   = req.version;
            q.line      = req.line;
            q.character = req.character;
            q.enc     = req.utf8 ? text::Encoding::Utf8 : text::Encoding::Utf16;
            q.russian = req.russian;
            q.auto_import           = req.auto_import;
            q.roots                 = req.roots;
            q.open_uris             = req.open_uris;
            q.readonly_roots        = req.readonly_roots;
            q.new_name              = req.new_name;
            q.include_declaration   = req.include_declaration;
            q.edit_document_changes = req.edit_document_changes;
            q.edit_annotations      = req.edit_annotations;
            ipc::NavResponse resp;
            resp.id = req.id;
            // Workspace-wide requests must see the files as they are on disk
            // right now.
            bool fresh = req.kind == ipc::NavKind::Warm
                         || req.kind == ipc::NavKind::References
                         || req.kind == ipc::NavKind::Rename;
            resp.indexed_files =
                static_cast<std::uint32_t>(nav_.prepare(q, fresh));
            switch (req.kind)
            {
                case ipc::NavKind::Warm:
                    resp.result_json = "null";
                    break;
                case ipc::NavKind::Hover:
                    resp.result_json = nav_.hover(q);
                    break;
                case ipc::NavKind::Definition:
                    resp.result_json = nav_.definition(q);
                    break;
                case ipc::NavKind::Completion:
                    resp.result_json = nav_.completion(q);
                    break;
                case ipc::NavKind::SignatureHelp:
                    resp.result_json = nav_.signature_help(q);
                    break;
                case ipc::NavKind::References:
                    resp.result_json = nav_.references(q);
                    break;
                case ipc::NavKind::PrepareRename:
                case ipc::NavKind::Rename:
                {
                    auto r = req.kind == ipc::NavKind::Rename
                                 ? nav_.rename(q)
                                 : nav_.prepare_rename(q);
                    if (!r.ok)
                    {
                        resp.refused     = true;
                        resp.result_json = std::move(r.error);
                    }
                    else
                    {
                        resp.result_json = std::move(r.json);
                    }
                    break;
                }
            }
            resp.analysis_us = static_cast<std::uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - t0
                )
                    .count()
            );
            return resp;
        }

        ipc::DiagnosticsResponse analyze(ipc::AnalyzeRequest const& req)
        {
            if (opts_.test_hooks)
            {
                if (req.text.starts_with("//!cppls-test:hang"))
                {
                    for (;;)
                    {
                        std::this_thread::sleep_for(std::chrono::seconds(1));
                    }
                }
                if (req.text.starts_with("//!cppls-test:crash"))
                {
                    std::abort();
                }
                if (req.text.starts_with("//!cppls-test:throw"))
                {
                    throw std::runtime_error("simulated analysis failure");
                }
            }
            auto        t0       = std::chrono::steady_clock::now();
            std::string src_key  = "src:" + req.uri;
            std::string opt_key  = "opt:" + req.uri;
            std::string diag_key = "diag:" + req.uri;
            std::string blob     = options_blob(req);
            std::string lint_path;
            // Configuration is an input even when the editor buffer hasn't
            // changed.
            if (opts_.lint)
            {
                if (auto file = pal::uri_to_path(req.uri))
                {
                    auto dir = std::filesystem::path(*file).parent_path();
                    while (!dir.empty())
                    {
                        std::error_code ec;
                        auto cfg = dir / ".cppls.toml";
                        if (!std::filesystem::is_regular_file(cfg, ec))
                            cfg = dir / "lint.toml";
                        if (std::filesystem::is_regular_file(cfg, ec))
                        {
                            lint_path = cfg.string();
                            blob += ";lint=" + lint_path;
                            std::ifstream in(cfg, std::ios::binary);
                            if (in)
                            {
                                blob.append(
                                    std::istreambuf_iterator<char>(in),
                                    std::istreambuf_iterator<char>()
                                );
                            }
                            break;
                        }
                        if (dir == dir.parent_path())
                        {
                            break;
                        }
                        dir = dir.parent_path();
                    }
                }
            }
            db_.set_input<std::string>(src_key, req.text);
            db_.set_input<std::string>(opt_key, blob);

            auto        before = db_.stats().computes;
            auto const& list   = db_.get<DiagList>(
                diag_key,
                [this,
                 mode = req.mode, memory = req.memory_mb, cpp29 = req.cpp29,
                 uri = req.uri,
                 src_key,
                 opt_key,
                 lint_path,
                 stdlib = req.stdlib_dir,
                 paths = req.module_paths](query::Db& d)
                {
                    std::string const& text = d.input<std::string>(src_key);
                    std::string const& ob   = d.input<std::string>(opt_key);
                    return run_frontend(
                        uri,
                        text,
                        ob.starts_with("ru=1"),
                        lint_path,
                        stdlib,
                        paths, mode, memory, cpp29
                    );
                }
            );

            ipc::DiagnosticsResponse resp;
            resp.id          = req.id;
            resp.version     = req.version;
            resp.cache_hit   = db_.stats().computes == before;
            resp.diags       = list.items;
            if (req.quick_fixes && !limited(resp.diags))
                suggest(req, lint_path, resp);
            resp.analysis_us = static_cast<std::uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - t0
                )
                    .count()
            );
            db_.evict_stale(64);
            return resp;
        }

        // A single insertion, deletion or substitution, or adjacent transposition.
        static bool near_name(std::string_view a, std::string_view b)
        {
            if (a == b || std::min(a.size(), b.size()) < 2) return false;
            if (a.size() < b.size()) std::swap(a, b);
            if (a.size() > b.size() + 1) return false;
            while (!b.empty() && a.front() == b.front())
            {
                a.remove_prefix(1);
                b.remove_prefix(1);
            }
            if (a.size() != b.size()) return a.substr(1) == b;
            return a.substr(1) == b.substr(1)
                || (a.size() >= 2 && a[0] == b[1] && a[1] == b[0]
                    && a.substr(2) == b.substr(2));
        }

        void suggest(ipc::AnalyzeRequest const& req, std::string const& lint,
                     ipc::DiagnosticsResponse& resp)
        {
            std::string_view src = req.text;
            if (src.size() > 512 * 1024 || resp.diags.empty()) return;
            skeleton::Skeleton sk;
            skeleton::detail::Scanner scanner(src, sk);
            scanner.run();
            auto tokens = scanner.take_tokens();
            auto word = [&](std::size_t i) {
                auto t = tokens[i];
                return src.substr(t.b, t.e - t.b);
            };
            auto ident = [&](std::size_t i) {
                return skeleton::detail::classify(tokens[i].type)
                       == skeleton::detail::Cls::Ident;
            };
            unsigned budget = 8;
            for (std::uint32_t k = 0; k < resp.diags.size() && budget; ++k)
            {
                auto const& d = resp.diags[k];
                if (d.lint || d.severity != 1 || d.begin > req.last || d.end < req.first)
                    continue;
                auto probe = [&](std::size_t b, std::size_t e, std::string replacement)
                {
                    if (!budget) return;
                    --budget;
                    auto changed = req.text;
                    changed.replace(b, e - b, replacement);
                    auto result = run_frontend(req.uri, changed, req.russian, lint,
                                               req.stdlib_dir, req.module_paths,
                                               req.mode, req.memory_mb, req.cpp29);
                    if (limited(result.items)) return;
                    // Permit independent errors only at their original (shifted)
                    // offsets. Never accept a different error on the same expression.
                    for (auto const& after : result.items)
                    {
                        if (after.lint || after.severity != 1) continue;
                        if (!std::ranges::any_of(resp.diags, [&](auto const& before) {
                            auto pos = before.begin < e ? before.begin
                                : before.begin - (e - b) + replacement.size();
                            return &before != &d && before.code == after.code
                                && before.message == after.message && pos == after.begin;
                        })) return;
                    }
                    resp.fixes.push_back({k, static_cast<std::uint32_t>(b),
                        static_cast<std::uint32_t>(e), std::move(replacement)});
                };
                auto first = std::ranges::lower_bound(tokens, d.begin, {},
                                                       &skeleton::detail::Tok::b);
                if (first == tokens.end()) continue;
                std::size_t i = first - tokens.begin();
                if (d.code == "LGT-00030013" || d.code == "LGT-00030001")
                {
                    if (!ident(i) || first->b != d.begin) continue;
                    std::set<std::string> names;
                    for (auto const& local : sk.locals)
                        if (local.scope_begin <= d.begin && d.begin < local.scope_end
                            && near_name(word(i), local.name)) names.insert(local.name);
                    for (auto const& symbol : sk.symbols)
                        if (near_name(word(i), symbol.name)) names.insert(symbol.name);
                    for (auto const& name : names) probe(first->b, first->e, name);
                }
                else if (d.code == "LGT-00070001")
                {
                    // A failed requires-clause can cover the enclosing function.
                    // Look for calls within that span, including nested calls.
                    for (; i + 2 < tokens.size() && tokens[i].b < d.end && budget; ++i)
                    {
                        if (!ident(i) || word(i + 1) != "(") continue;
                        std::optional<std::size_t> previous;
                        for (auto j = i + 2; j + 1 < tokens.size() && budget; ++j)
                        {
                            bool unary = word(j) == "&" || word(j) == "*";
                            if (unary) ++j;
                            if (j + 1 >= tokens.size() || tokens[j].e > d.end || !ident(j)
                                || (word(j + 1) != "," && word(j + 1) != ")")) break;
                            if (unary)
                            {
                                probe(tokens[j-1].b, tokens[j-1].e, "");
                                previous.reset();
                            }
                            else
                            {
                                probe(tokens[j].b, tokens[j].b, "&");
                                probe(tokens[j].b, tokens[j].b, "*");
                                if (previous && word(*previous) != word(j))
                                {
                                    auto left = tokens[*previous];
                                    auto separator = src.substr(left.e, tokens[j].b - left.e);
                                    // A comment may belong to a specific argument.
                                    if (separator.find_first_not_of(" ,\t\n\r") == std::string_view::npos)
                                        probe(left.b, tokens[j].e, std::string(word(j))
                                            + std::string(separator) + std::string(word(*previous)));
                                }
                                previous = j;
                            }
                            if (word(j + 1) == ")") break;
                            ++j; // comma
                        }
                    }
                }
                else if (d.code == "LGT-00100001" || d.code == "LGT-00260006")
                {
                    // Luna may point to the enclosing function for member access.
                    for (; i + 1 < tokens.size() && tokens[i].b < d.end && budget; ++i)
                        if ((word(i) == "." || word(i) == "->") && ident(i+1))
                            probe(tokens[i].b, tokens[i].e, word(i) == "." ? "->" : ".");
                }
            }
        }

        static bool limited(std::vector<ipc::Diag> const& items)
        {
            return !items.empty() && items.front().code == "analysis.limited";
        }

        static DiagList lexical(std::string const& text, bool russian,
                                drv::DriverOptions const& o)
        {
            DiagList out;
            out.items.push_back({0, 0, 3, "analysis.limited",
                russian ? "Большой объём исходников. Доступны лексическая проверка и навигация. Для полной проверки запустите lunac --check."
                        : "Large source graph. Lexical diagnostics and navigation are available. Run lunac --check for full analysis."});
            auto broker = light::diagnostics::DiagnosticMessageBroker::Create({
                .sinks = {[&](light::diagnostics::DiagnosticEvent const& ev)
                {
                    if (out.items.size() <= 100)
                    {
                        auto const& r = ev.request.primary_range;
                        auto begin = std::min<std::size_t>(r.begin, text.size());
                        auto end = std::clamp<std::size_t>(r.end, begin, text.size());
                        out.items.push_back({std::uint32_t(begin), std::uint32_t(end),
                            std::uint8_t(ev.LspSeverity()), ev.stable_id, ev.message});
                    }
                    return true;
                }}
            });
            light::lexer::LexerOptions lo{};
            lo.language = o.language;
            lo.broker = broker.get();
            light::lexer::LightLexer lexer(std::move(lo),
                light::parser::generalized::SyntaxLexerProfile(o.language_profile));
            for ([[maybe_unused]] auto&& token : lexer.process(text)) {}
            broker->Flush().get();
            return out;
        }

        DiagList run_frontend(
            std::string const&              uri,
            std::string const&              text,
            bool                            russian,
            std::string const&              lint_path,
            std::string const&              stdlib,
            std::vector<std::string> const& module_paths,
            std::uint32_t mode, std::uint32_t memory, bool cpp29
        )
        {
            drv::DriverOptions o{};
            if (light::codegen::host_os == light::codegen::TargetOS::Linux)
            {
                o.os = light::codegen::host_os;
                o.platform = drv::TargetPlatform::Linux;
            }
            o.emit        = drv::EmitKind::CheckOnly;
            o.language    = russian ? light::codegen::DiagLanguage::Russian
                                    : light::codegen::DiagLanguage::English;
            o.diag_stream = nullptr;
            if (cpp29)
                o.language_profile.version = light::ast::LanguageVersion::Cpp29Draft;
            // Keep room for parser charts, semantic graphs and the index.
            // Parity explicitly requests the same work as the CLI.
            if (mode != 3)
                o.analysis_source_limit = std::size_t(std::max(memory, 1u))
                                        * (mode == 1 ? 96u : 192u);
            if (!mode || (o.analysis_source_limit && text.size() > o.analysis_source_limit))
                return lexical(text, russian, o);
            o.enable_lint = opts_.lint;
            o.stdlib_dir = stdlib;
            o.module_search_paths = module_paths;
            std::string name      = pal::uri_to_path(uri).value_or(uri);
            o.inputs.push_back(
                drv::InputUnit{.name = name, .source_text = text}
            );
            o.lint_config = lint_path;
            drv::DriverResult res;
            try
            {
                res = driver_.run(o);
            }
            catch (std::bad_alloc const&)
            {
                if (mode == 3) throw;
                return lexical(text, russian, o);
            }
            if (res.analysis_deferred)
                return lexical(text, russian, o);

            DiagList out;
            for (auto const& ev : res.diagnostics_log)
            {
                ipc::Diag d;
                auto      b0 = std::min<std::size_t>(
                    static_cast<std::size_t>(ev.request.primary_range.begin),
                    text.size()
                );
                auto b1 = std::min<std::size_t>(
                    static_cast<std::size_t>(ev.request.primary_range.end),
                    text.size()
                );
                if (b1 <= b0)
                {
                    b1 = std::min(b0 + 1, text.size());
                }
                d.begin = static_cast<std::uint32_t>(b0);
                d.end   = static_cast<std::uint32_t>(b1);
                d.severity =
                    ev.severity == light::diagnostics::Severity::Warning ? 2
                    : ev.severity == light::diagnostics::Severity::Note  ? 3
                                                                         : 1;
                // Imported diagnostics have offsets in a different file.
                // Keep the error visible but never offer a local text edit.
                auto const& file = ev.request.primary_range.filename;
                bool foreign = !file.empty() && file != name;
                if (foreign) d.begin = d.end = 0;
                d.code = foreign ? "import.diagnostic" :
                    !ev.stable_id.empty()
                        ? ev.stable_id
                        : std::format(
                              "E{:08X}",
                              static_cast<std::uint32_t>(ev.request.msg.e_code)
                          );
                d.message = drv::i18n::localize_diagnostic_message(
                    ev.message,
                    russian ? light::codegen::DiagLanguage::Russian
                            : light::codegen::DiagLanguage::English
                );
                auto const code = ev.request.msg.e_code;
                if (code == light::diagnostics::ErrorCode::InternalUnexpectedException
                    && std::ranges::find(ev.request.arguments, "std::bad_alloc")
                       != ev.request.arguments.end())
                {
                    if (mode != 3) return lexical(text, russian, o);
                    d.begin = d.end = 0;
                    d.message = russian
                        ? "Для анализа не хватило памяти. Проверьте server.memoryBudgetMB в .luna-ls.toml и перезапустите Luna LS."
                        : "Analysis ran out of memory. Check server.memoryBudgetMB in .luna-ls.toml and restart Luna LS.";
                }
                if ((code == light::diagnostics::ErrorCode::ParserAmbiguousParse
                     || code
                            == light::diagnostics::ErrorCode::
                                NameLookupDependentLookupFailure)
                    && !ev.request.note.empty())
                {
                    d.message += "\n" + ev.request.note;
                }
                out.items.push_back(std::move(d));
            }
            for (auto const& f : res.lint_findings)
            {
                if (mode != 3 && f.rule_id == "lint.internal"
                    && f.message == "std::bad_alloc")
                    return lexical(text, russian, o);
                if ((!f.file.empty() && f.file != name) || f.byte_begin > f.byte_end || f.byte_end > text.size())
                {
                    continue;
                }
                ipc::Diag d;
                d.begin    = static_cast<std::uint32_t>(f.byte_begin);
                d.end      = static_cast<std::uint32_t>(f.byte_end);
                d.severity = f.severity == 2 ? 1 : f.severity == 1 ? 2 : 3;
                d.code     = f.rule_id;
                d.message  = f.message;
                d.lint     = true;
                out.items.push_back(std::move(d));
            }
            return out;
        }

        Options             opts_;
        query::Db           db_;
        nav::Navigator      nav_;
        drv::CompilerDriver driver_{};
    };

}  // namespace cppls::worker
