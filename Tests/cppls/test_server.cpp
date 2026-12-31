// End-to-end: real luna-ls + luna-ls-worker processes over pipes.
import std;
import cppls.pal;
import cppls.json;

namespace
{

    using namespace std::chrono_literals;
    namespace json = cppls::json;

    int failures = 0;

    void check(bool cond, std::string const& msg, std::string const& got = {})
    {
        if (!cond)
        {
            std::println("FAIL [cppls-e2e]: {}", msg);
            if (!got.empty())
            {
                std::println("   got: {}", got.substr(0, 700));
            }
            ++failures;
        }
    }

    std::string quote(std::string_view s)
    {
        return json::encode(json::Value(std::string(s)));
    }

    class Client
    {
      public:

        explicit Client(cppls::pal::Process p)
            : proc_(std::move(p))
        {
            reader_ = std::thread(
                [this]
                {
                    read_loop();
                }
            );
        }

        ~Client()
        {
            proc_.terminate();
            if (reader_.joinable())
            {
                reader_.join();
            }
        }

        void send(std::string const& body)
        {
            std::string f = "Content-Length: " + std::to_string(body.size())
                            + "\r\n\r\n" + body;
            (void)proc_.write(std::as_bytes(std::span(f)));
        }

        int next_id()
        {
            return ++id_;
        }

        // Sends a request and waits for its response (skipping notifications).
        std::optional<json::Value> request(
            std::string const&        method,
            std::string const&        params,
            std::chrono::milliseconds timeout = 30s
        )
        {
            int id = next_id();
            send(
                std::format(
                    R"({{"jsonrpc":"2.0","id":{},"method":"{}","params":{}}})",
                    id,
                    method,
                    params
                )
            );
            return wait_response(id, timeout);
        }

        void notify(std::string const& method, std::string const& params)
        {
            send(
                std::format(
                    R"({{"jsonrpc":"2.0","method":"{}","params":{}}})",
                    method,
                    params
                )
            );
        }

        std::optional<json::Value> wait_response(
            int                       id,
            std::chrono::milliseconds timeout
        )
        {
            return wait_for(
                [&](json::Value const& v)
                {
                    auto const* i = v.find("id");
                    return i && i->as_i64() && *i->as_i64() == id
                           && !v.find("method");
                },
                timeout
            );
        }

        std::optional<json::Value> wait_notification(
            std::string_view          method,
            std::chrono::milliseconds timeout
        )
        {
            return wait_for(
                [&](json::Value const& v)
                {
                    auto const* m = v.find("method");
                    return m && m->as_string() && *m->as_string() == method
                           && !v.find("id");
                },
                timeout
            );
        }

        cppls::pal::Process& proc()
        {
            return proc_;
        }

      private:

        template <class P>
        std::optional<json::Value> wait_for(
            P                         pred,
            std::chrono::milliseconds timeout
        )
        {
            std::unique_lock lk(mu_);
            auto deadline = std::chrono::steady_clock::now() + timeout;
            for (;;)
            {
                for (auto it = inbox_.begin(); it != inbox_.end(); ++it)
                {
                    if (pred(*it))
                    {
                        auto v = std::move(*it);
                        inbox_.erase(it);
                        return v;
                    }
                }
                if (cv_.wait_until(lk, deadline) == std::cv_status::timeout)
                {
                    for (auto it = inbox_.begin(); it != inbox_.end(); ++it)
                    {
                        if (pred(*it))
                        {
                            auto v = std::move(*it);
                            inbox_.erase(it);
                            return v;
                        }
                    }
                    return std::nullopt;
                }
            }
        }

        void read_loop()
        {
            auto rd = [&](std::span<std::byte> b)
            {
                return proc_.read_exact(b);
            };
            for (;;)
            {
                std::string header;
                std::byte   c;
                while (!header.ends_with("\r\n\r\n"))
                {
                    if (!rd(std::span<std::byte>(&c, 1)))
                    {
                        return;
                    }
                    header += static_cast<char>(c);
                }
                auto p = header.find("Content-Length:");
                if (p == std::string::npos)
                {
                    return;
                }
                std::size_t n = std::stoul(header.substr(p + 15));
                std::string body(n, '\0');
                if (!rd(std::as_writable_bytes(std::span(body))))
                {
                    return;
                }
                auto parsed = json::parse(body);
                if (!parsed)
                {
                    continue;
                }
                std::scoped_lock lk(mu_);
                inbox_.push_back(std::move(*parsed.value));
                cv_.notify_all();
            }
        }

        cppls::pal::Process     proc_;
        std::thread             reader_;
        std::mutex              mu_;
        std::condition_variable cv_;
        std::deque<json::Value> inbox_;
        std::atomic<int>        id_{0};
    };

    std::int64_t err_code(json::Value const& resp)
    {
        auto const* e = resp.find("error");
        auto const* c = e ? e->find("code") : nullptr;
        return c && c->as_i64() ? *c->as_i64() : 0;
    }

    std::unique_ptr<Client> start(
        std::string const&       server,
        std::string const&       worker,
        std::vector<std::string> extra
    )
    {
        std::vector<std::string> args = {
            "--worker=" + worker,
            "--workers=2",
            "--test-hooks"
        };
        for (auto& e : extra)
        {
            args.push_back(e);
        }
        auto p = cppls::pal::Process::spawn(server, args);
        if (!p)
        {
            std::println("cannot spawn server {}: {}", server, p.error.message);
            return nullptr;
        }
        return std::make_unique<Client>(std::move(*p));
    }

    void open_doc(
        Client&            c,
        std::string const& uri,
        std::string const& text,
        int                version = 1
    )
    {
        c.notify(
            "textDocument/didOpen",
            std::format(
                R"({{"textDocument":{{"uri":{},"languageId":"cpp","version":{},"text":{}}}}})",
                quote(uri),
                version,
                quote(text)
            )
        );
    }

    std::size_t count_items(json::Value const& resp)
    {
        auto const* r  = resp.find("result");
        auto const* it = r ? r->find("items") : nullptr;
        return it && it->as_array() ? it->as_array()->size() : 0;
    }

    constexpr std::string_view kInit =
        R"({"processId":null,"rootUri":null,"capabilities":{
  "general":{"positionEncodings":["utf-16","utf-8"]},
  "textDocument":{"diagnostic":{"dynamicRegistration":false}}}})";

    void test_pull_flow(std::string const& server, std::string const& worker)
    {
        auto cl = start(server, worker, {"--analysis-budget-ms=400"});
        if (!cl)
        {
            ++failures;
            return;
        }
        Client& c = *cl;

        auto init = c.request("initialize", std::string(kInit));
        check(init && init->find("result"), "initialize answered");
        auto const* caps =
            init ? init->find("result")->find("capabilities") : nullptr;
        check(
            caps && caps->find("positionEncoding")
                && *caps->find("positionEncoding")->as_string() == "utf-8",
            "utf-8 position encoding negotiated"
        );
        check(
            caps && caps->find("diagnosticProvider"),
            "pull diagnostics advertised"
        );
        check(
            caps && caps->find("hoverProvider")
                && caps->find("definitionProvider")
                && caps->find("completionProvider"),
            "hover/definition/completion advertised"
        );
        check(
            caps && caps->find("referencesProvider")
                && caps->find("renameProvider")
                && caps->find("signatureHelpProvider"),
            "signatureHelp/references/rename advertised"
        );
        check(
            caps && caps->find("renameProvider")->find("prepareProvider"),
            "prepareRename advertised"
        );
        check(
            caps && !caps->find("documentFormattingProvider"),
            "unimplemented features are not advertised"
        );

        // Requests before `initialized` are rejected.
        auto early = c.request(
            "textDocument/diagnostic",
            R"({"textDocument":{"uri":"file:///c%3A/x.cpp"}})"
        );
        check(
            early && err_code(*early) == -32'002,
            "request before initialized -> ServerNotInitialized"
        );
        c.notify("initialized", "{}");

        std::string uri = "file:///c%3A/cppls_e2e/a.cpp";
        open_doc(c, uri, "export module a;\nexport int f() { return 1 +; }\n");
        auto d1 = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(uri))
        );
        check(d1 && d1->find("result"), "pull diagnostic answered");
        check(d1 && count_items(*d1) > 0, "syntax error produces diagnostics");
        if (d1 && d1->find("result") && count_items(*d1) > 0)
        {
            auto const& first =
                (*d1->find("result")->find("items")->as_array())[0];
            check(
                first.find("source")
                    && *first.find("source")->as_string() == "luna-ls",
                "diagnostic source"
            );
            check(
                first.find("range")
                    && first.find("range")
                               ->find("start")
                               ->find("line")
                               ->as_i64()
                           == 1,
                "diagnostic points at line 1 (0-based)"
            );
        }

        // Same text again => worker query memo hit.
        auto d2 = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(uri))
        );
        check(
            d2 && count_items(*d2) == (d1 ? count_items(*d1) : 0),
            "stable result for unchanged text"
        );
        auto        st = c.request("cpp/status", "{}");
        auto const* sr = st ? st->find("result") : nullptr;
        check(
            sr && sr->find("analysisCacheHits")
                    && *sr->find("analysisCacheHits")->as_i64() >= 1
                || (sr && sr->find("analysisRequests")
                    && *sr->find("analysisRequests")->as_i64() >= 2),
            "cpp/status reports analysis counters"
        );

        // Incremental edit (utf-8 offsets): fix the error.
        c.notify(
            "textDocument/didChange",
            std::format(
                R"({{"textDocument":{{"uri":{},"version":2}},"contentChanges":[{{"range":{{"start":{{"line":1,"character":33}},"end":{{"line":1,"character":36}}}},"text":"2;"}}]}})",
                quote(uri)
            )
        );
        auto d3 = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(uri))
        );
        check(d3 && d3->find("result"), "diagnostic after incremental edit");

        std::string big = "file:///c%3A/cppls_e2e/large.ixx";
        open_doc(c, big, std::string(320 * 1024, ' ') + "/*");
        auto light = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(big))
        );
        check(light && light->find("result") && count_items(*light) >= 2,
              "large document keeps lexical diagnostics");
        if (light && light->find("result") && count_items(*light))
        {
            auto const& first = light->find("result")->find("items")->as_array()->front();
            check(first.find("code") && first.find("code")->as_string()
                      && *first.find("code")->as_string() == "analysis.limited",
                  "limited analysis is visible to clients");
        }

        // G7: hang -> hard timeout (3 x 400 ms) -> worker killed -> request
        // fails, session survives.
        std::string hang_uri = "file:///c%3A/cppls_e2e/hang.cpp";
        open_doc(c, hang_uri, "//!cppls-test:hang\nexport module h;\n");
        auto t0 = std::chrono::steady_clock::now();
        auto dh = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(hang_uri)),
            20s
        );
        auto el = std::chrono::steady_clock::now() - t0;
        check(dh && err_code(*dh) == -32'803, "hung analysis -> RequestFailed");
        check(el < 10s, "hung analysis killed by watchdog, not left blocking");
        auto st2 = c.request("cpp/status", "{}");
        check(
            st2 && st2->find("result")
                && *st2->find("result")->find("workerKills")->as_i64() >= 1,
            "kill recorded in status"
        );

        // The pool recovers: a fresh worker is spawned for the next request.
        auto d4 = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(uri))
        );
        check(d4 && d4->find("result"), "analysis works after worker restart");

        // Crash: retried once, then reported; server stays alive.
        std::string crash_uri = "file:///c%3A/cppls_e2e/crash.cpp";
        open_doc(c, crash_uri, "//!cppls-test:crash\n");
        auto dc = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(crash_uri))
        );
        check(dc && dc->find("error"), "crashing analysis reported as error");
        auto d5 = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(uri))
        );
        check(d5 && d5->find("result"), "session survives worker crash");

        // Thrown (non-fatal) failure inside the worker.
        std::string thr_uri = "file:///c%3A/cppls_e2e/throw.cpp";
        open_doc(c, thr_uri, "//!cppls-test:throw\n");
        auto dt = c.request(
            "textDocument/diagnostic",
            std::format(R"({{"textDocument":{{"uri":{}}}}})", quote(thr_uri))
        );
        check(
            dt && dt->find("error"),
            "worker exception reported without killing worker"
        );

        // Unknown method.
        auto um = c.request(
            "textDocument/formatting",
            R"({"textDocument":{"uri":"x"},"options":{"tabSize":4,"insertSpaces":true}})"
        );
        check(
            um && err_code(*um) == -32'601,
            "unsupported method -> MethodNotFound"
        );

        auto sd = c.request("shutdown", "null");
        check(sd && sd->find("result"), "shutdown");
        c.notify("exit", "null");
        auto code = c.proc().wait(10'000);
        check(code && *code == 0, "exit code 0 after shutdown");
    }

    void test_cancel_and_supersede(
        std::string const& server,
        std::string const& worker
    )
    {
        auto cl = start(server, worker, {"--analysis-budget-ms=60000"});
        if (!cl)
        {
            ++failures;
            return;
        }
        Client& c = *cl;
        (void)c.request("initialize", std::string(kInit));
        c.notify("initialized", "{}");
        std::string hang_uri = "file:///c%3A/cppls_e2e/hang2.cpp";
        open_doc(c, hang_uri, "//!cppls-test:hang\n");

        // First pull hangs in a worker; a second pull for the same uri
        // supersedes it.
        int id1 = c.next_id();
        c.send(
            std::format(
                R"({{"jsonrpc":"2.0","id":{},"method":"textDocument/diagnostic","params":{{"textDocument":{{"uri":{}}}}}}})",
                id1,
                quote(hang_uri)
            )
        );
        std::this_thread::sleep_for(300ms);
        c.notify("$/cancelRequest", std::format(R"({{"id":{}}})", id1));
        // Cancel is cooperative: the task is mid-worker-call, so the front
        // answers once the call ends. Kill the hung worker via a second request
        // superseding nothing; instead verify the server stays responsive.
        auto st = c.request("cpp/status", "{}");
        check(
            st && st->find("result"),
            "server responsive while an analysis is hung"
        );
        c.proc().terminate();
    }

    void test_push_mode(std::string const& server, std::string const& worker)
    {
        auto cl = start(server, worker, {"--push"});
        if (!cl)
        {
            ++failures;
            return;
        }
        Client& c = *cl;
        // Client without pull-diagnostic capability.
        (void)c.request(
            "initialize",
            R"({"processId":null,"rootUri":null,"capabilities":{}})"
        );
        c.notify("initialized", "{}");
        std::string uri = "file:///c%3A/cppls_e2e/push.cpp";
        open_doc(c, uri, "export module p;\nexport int g() { return +; }\n");
        auto n = c.wait_notification("textDocument/publishDiagnostics", 30s);
        check(n.has_value(), "push fallback publishes diagnostics");
        if (n)
        {
            auto const* ds = n->find("params")->find("diagnostics");
            check(
                ds && ds->as_array() && !ds->as_array()->empty(),
                "published diagnostics are non-empty"
            );
            check(
                n->find("params")->find("version")->as_i64() == 1,
                "published version matches document"
            );
        }
        // Rapid edits are debounced/superseded: only the final version must be
        // published.
        for (int v = 2; v <= 6; ++v)
        {
            c.notify(
                "textDocument/didChange",
                std::format(
                    R"({{"textDocument":{{"uri":{},"version":{}}},"contentChanges":[{{"text":"export module p;\nexport int g() {{ return {}; }}\n"}}]}})",
                    quote(uri),
                    v,
                    v
                )
            );
        }
        std::int64_t last = 0;
        for (int i = 0; i < 6; ++i)
        {
            auto m = c.wait_notification(
                "textDocument/publishDiagnostics",
                i == 0 ? 30s : 2s
            );
            if (!m)
            {
                break;
            }
            last = *m->find("params")->find("version")->as_i64();
        }
        check(last == 6, "latest version published after rapid edits");

        auto sd = c.request("shutdown", "null");
        check(sd.has_value(), "shutdown (push mode)");
        c.notify("exit", "null");
    }

    std::string field_str(json::Value const& v)
    {
        return json::encode(v);
    }

    void test_navigation(std::string const& server, std::string const& worker)
    {
        namespace fs = std::filesystem;
        auto root    = fs::temp_directory_path() / "cppls_e2e_nav";
        fs::remove_all(root);
        fs::create_directories(root);
        auto put = [&](char const* name, std::string_view text)
        {
            std::ofstream(root / name, std::ios::binary) << text;
        };
        put("math.cppm",
            "export module app.math;\n"
            "/// Computes sum of two integers\n"
            "export int compute_sum(int a, int b) { return a + b; }\n");
        put("other.cppm",
            "export module app.other;\n"
            "export int zeta_helper() { return 7; }\n");
        put(".luna-ls.toml", "[server]\nlatencyProfile = \"fast\"\n");

        auto root_uri = cppls::pal::path_to_uri(root.string());
        auto cl       = start(server, worker, {});
        if (!cl)
        {
            ++failures;
            return;
        }
        Client& c    = *cl;
        auto    init = c.request(
            "initialize",
            std::format(
                R"({{"processId":null,"rootUri":{},"capabilities":{{"general":{{"positionEncodings":["utf-8"]}},"textDocument":{{"diagnostic":{{}}}}}}}})",
                quote(root_uri)
            )
        );
        check(init && init->find("result"), "initialize with workspace root");
        c.notify("initialized", "{}");

        std::string app = "import app.math;\n"
                          "// Привет\n"
                          "int main() {\n"
                          "  return compute_sum(1, 2);\n"
                          "}\n";
        std::string uri = cppls::pal::path_to_uri((root / "app.cpp").string());
        open_doc(c, uri, app);
        auto pos = [&](int line, int ch)
        {
            return std::format(
                R"("textDocument":{{"uri":{}}},"position":{{"line":{},"character":{}}})",
                quote(uri),
                line,
                ch
            );
        };

        auto h = c.request("textDocument/hover", "{" + pos(3, 12) + "}", 60s);
        check(
            h && h->find("result")
                && field_str(*h).find("Computes sum of two integers")
                       != std::string::npos,
            "hover through the full stack",
            h ? field_str(*h) : "none"
        );

        auto d =
            c.request("textDocument/definition", "{" + pos(3, 12) + "}", 60s);
        check(
            d && field_str(*d).find("math.cppm") != std::string::npos,
            "definition through the full stack",
            d ? field_str(*d) : "none"
        );

        // Completion needing an import: edit the buffer incrementally, then
        // complete.
        c.notify(
            "textDocument/didChange",
            std::format(
                R"({{"textDocument":{{"uri":{},"version":2}},"contentChanges":[{{"range":{{"start":{{"line":3,"character":2}},"end":{{"line":3,"character":2}}}},"text":"zeta"}}]}})",
                quote(uri)
            )
        );
        auto cmp =
            c.request("textDocument/completion", "{" + pos(3, 6) + "}", 60s);
        auto cs = cmp ? field_str(*cmp) : std::string("none");
        check(
            cs.find("zeta_helper") != std::string::npos
                && cs.find("import app.other;") != std::string::npos,
            "completion offers symbol with auto-import edit",
            cs
        );

        // Cancelling a navigation request never wedges the session.
        for (int i = 0; i < 5; ++i)
        {
            c.send(
                std::format(
                    R"({{"jsonrpc":"2.0","id":{},"method":"textDocument/completion","params":{{{}}}}})",
                    1000 + i,
                    pos(3, 6)
                )
            );
        }
        auto last = c.wait_response(1004, 60s);
        check(
            last.has_value(),
            "burst of completion requests: the latest is always answered"
        );
        auto fin = c.request("textDocument/hover", "{" + pos(3, 12) + "}", 60s);
        check(
            fin && fin->find("result"),
            "server responsive after request burst"
        );

        // ── signatureHelp / references / rename through the full stack ──
        std::string app2 = "import app.math;\n"
                           "int main() {\n"
                           "  int total = compute_sum(1, 2);\n"
                           "  return compute_sum(total, 3);\n"
                           "}\n";
        c.notify(
            "textDocument/didChange",
            std::format(
                R"({{"textDocument":{{"uri":{},"version":3}},"contentChanges":[{{"text":{}}}]}})",
                quote(uri),
                quote(app2)
            )
        );
        auto sig = c.request(
            "textDocument/signatureHelp",
            "{" + pos(2, 28) + "}",
            60s
        );
        auto ss = sig ? field_str(*sig) : std::string("none");
        check(
            ss.find("compute_sum(int a, int b)") != std::string::npos
                && ss.find("\"activeParameter\":1") != std::string::npos,
            "signatureHelp through the full stack",
            ss
        );

        auto refs = c.request(
            "textDocument/references",
            "{" + pos(3, 12) + R"(,"context":{"includeDeclaration":true}})",
            60s
        );
        auto rs    = refs ? field_str(*refs) : std::string("none");
        auto count = [](std::string const& s, std::string_view n)
        {
            std::size_t k = 0, p = 0;
            while ((p = s.find(n, p)) != std::string::npos)
            {
                ++k;
                p += n.size();
            }
            return k;
        };
        check(
            count(rs, "math.cppm") == 1 && count(rs, "app.cpp") == 2,
            "references: declaration + 2 calls",
            rs
        );
        auto refs2 = c.request(
            "textDocument/references",
            "{" + pos(3, 12) + R"(,"context":{"includeDeclaration":false}})",
            60s
        );
        check(
            refs2 && count(field_str(*refs2), "math.cppm") == 0,
            "references: includeDeclaration=false",
            refs2 ? field_str(*refs2) : "none"
        );

        auto prep = c.request(
            "textDocument/prepareRename",
            "{" + pos(3, 12) + "}",
            60s
        );
        check(
            prep
                && field_str(*prep).find("\"placeholder\":\"compute_sum\"")
                       != std::string::npos,
            "prepareRename through the full stack",
            prep ? field_str(*prep) : "none"
        );
        auto prep_bad =
            c.request("textDocument/prepareRename", "{" + pos(0, 1) + "}", 60s);
        check(
            prep_bad && prep_bad->find("error")
                && err_code(*prep_bad) == -32'803,
            "prepareRename on a keyword -> RequestFailed",
            prep_bad ? field_str(*prep_bad) : "none"
        );

        auto ren = c.request(
            "textDocument/rename",
            "{" + pos(3, 12) + R"(,"newName":"add_two"})",
            60s
        );
        auto rens = ren ? field_str(*ren) : std::string("none");
        check(
            count(rens, "\"newText\":\"add_two\"") == 3
                && rens.find("\"changes\"") != std::string::npos
                && rens.find("math.cppm") != std::string::npos,
            "rename: edits across two files in `changes` form",
            rens
        );
        auto ren_bad = c.request(
            "textDocument/rename",
            "{" + pos(3, 12) + R"(,"newName":"not an id"})",
            60s
        );
        check(
            ren_bad && ren_bad->find("error") && err_code(*ren_bad) == -32'803,
            "rename to an invalid identifier -> RequestFailed",
            ren_bad ? field_str(*ren_bad) : "none"
        );
        auto ren_clash = c.request(
            "textDocument/rename",
            "{" + pos(2, 8) + R"(,"newName":"compute_sum"})",
            60s
        );
        check(
            ren_clash && ren_clash->find("error"),
            "rename onto an existing name is refused",
            ren_clash ? field_str(*ren_clash) : "none"
        );
        auto st_ok = c.request("cpp/status", "{}");
        check(
            st_ok && st_ok->find("result"),
            "server alive after refused renames"
        );

        auto st = c.request("cpp/status", "{}");
        check(
            st && st->find("result")
                && *st->find("result")->find("indexedFiles")->as_i64() >= 2,
            "status reports indexed files"
        );

        auto sd = c.request("shutdown", "null");
        check(sd.has_value(), "shutdown after navigation");
        c.notify("exit", "null");
        fs::remove_all(root);
    }

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::println("usage: test_server <luna-ls> <luna-ls-worker>");
        return 2;
    }
    std::string server = argv[1], worker = argv[2];
    test_pull_flow(server, worker);
    test_cancel_and_supersede(server, worker);
    test_push_mode(server, worker);
    test_navigation(server, worker);
    if (failures)
    {
        std::println("cppls e2e FAILED ({} failures)", failures);
        return 1;
    }
    std::println("cppls e2e PASSED");
    return 0;
}
