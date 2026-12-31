// RFC-0001 §5.1, §11, §12: Front process. Speaks LSP, routes work to isolated
// analysis workers through the scheduler. Imports NO compiler frontend, so an
// analysis crash can never take the session down (G7).
export module cppls.front;

import std;
import cppls.json;
import cppls.lsp;
import cppls.text;
import cppls.ipc;
import cppls.pal;
import cppls.sched;
import cppls.config;
import cppls.query;

export namespace cppls::front
{

    namespace json         = cppls::json;
    namespace proto        = cppls::lsp;
    using PositionEncoding = text::Encoding;
    using text::Position;

    struct ServerOptions
    {
        std::string              worker_exe;
        std::vector<std::string> worker_args;
        std::uint32_t            workers = 0;  // 0 => from config
        std::uint32_t            analysis_budget_ms =
            10'000;  // diagnostics soft budget; hard = 3x
        std::uint32_t debounce_min_ms = 30, debounce_max_ms = 200;
        bool          force_push =
            false;  // always push diagnostics (tests / old clients)
        std::string language = "en";  // "ru" | "en"
        std::vector<std::string>
                      stdlib_dirs;  // extra indexed roots (standard library)
        std::uint32_t nav_budget_ms =
            2000;  // hover/definition/completion soft budget; hard = 3x
        std::uint32_t workspace_budget_ms =
            8000;  // references/rename soft budget; hard = 3x
    };

    // ── Worker pool with kill/restart (§12.3) ────────────────────────────────

    class WorkerPool
    {
      public:

        WorkerPool(
            std::string              exe,
            std::vector<std::string> args,
            std::size_t              n,
            std::uint64_t            mem_limit
        )
            : exe_(std::move(exe))
            , args_(std::move(args))
            , mem_limit_(mem_limit)
            , slots_(std::max<std::size_t>(n, 1))
        {}

        enum class Status
        {
            Ok,
            WorkerFailed,
            Rejected,
            TimedOut,
            SpawnFailed
        };

        struct Raw
        {
            Status                 status = Status::Ok;
            ipc::Type              type   = ipc::Type::Error;
            std::vector<std::byte> payload;
            std::string            error;
        };

        struct Reply
        {
            Status                   status = Status::Ok;
            ipc::DiagnosticsResponse diags;
            std::string              error;
        };

        struct NavReply
        {
            Status           status = Status::Ok;
            ipc::NavResponse nav;
            std::string      error;
        };

        // `label` identifies the call so the watchdog can kill the right
        // worker.
        Raw transact(
            std::vector<std::byte> const& frame,
            std::string const&            label
        )
        {
            std::size_t idx = acquire(label);
            struct Lease
            {
                WorkerPool& pool;
                std::size_t slot;
                ~Lease() { pool.release(slot); }
            } lease{*this, idx};
            Raw r = call(idx, frame);
            // A crash (not a timeout) is retried once on a fresh worker: all
            // requests are safe and pure.
            if (r.status == Status::WorkerFailed && !was_killed(idx))
            {
                ++restarts_;
                r = call(idx, frame);
            }
            return r;
        }

        Reply analyze(ipc::AnalyzeRequest const& req, std::string const& label)
        {
            Raw   raw = transact(req.encode(), label);
            Reply r;
            r.status = raw.status;
            r.error  = raw.error;
            if (raw.status != Status::Ok)
            {
                return r;
            }
            auto d = ipc::DiagnosticsResponse::decode(raw.payload);
            if (!d)
            {
                r.status = Status::WorkerFailed;
                r.error  = "corrupt worker reply";
                return r;
            }
            r.diags = std::move(*d);
            if (r.diags.cache_hit)
            {
                ++cache_hits_;
            }
            return r;
        }

        NavReply navigate(ipc::NavRequest const& req, std::string const& label)
        {
            Raw      raw = transact(req.encode(), label);
            NavReply r;
            r.status = raw.status;
            r.error  = raw.error;
            if (raw.status != Status::Ok)
            {
                return r;
            }
            auto d = ipc::NavResponse::decode(raw.payload);
            if (!d)
            {
                r.status = Status::WorkerFailed;
                r.error  = "corrupt worker reply";
                return r;
            }
            r.nav          = std::move(*d);
            indexed_files_ = r.nav.indexed_files;
            return r;
        }

        void kill_label(std::string const& label)
        {
            std::scoped_lock lk(mu_);
            for (auto& s : slots_)
            {
                if (s.busy && s.label == label && s.proc.valid())
                {
                    s.killed = true;
                    s.proc.kill();
                    ++kills_;
                }
            }
        }

        void shutdown()
        {
            std::scoped_lock lk(mu_);
            stopping_ = true;
            for (auto& s : slots_)
            {
                if (!s.proc.valid())
                {
                    continue;
                }
                // Only the owner may close handles while a call is reading.
                if (s.busy)
                {
                    s.killed = true;
                    s.proc.kill();
                    continue;
                }
                (void)s.proc.write(ipc::encode_simple(ipc::Type::Quit));
                s.proc.terminate();
            }
        }

        [[nodiscard]] std::size_t size() const
        {
            return slots_.size();
        }

        [[nodiscard]] std::size_t alive() const
        {
            std::scoped_lock lk(mu_);
            std::size_t      n = 0;
            for (auto const& s : slots_)
            {
                n += s.proc.valid() && s.proc.alive();
            }
            return n;
        }

        [[nodiscard]] std::uint64_t restarts() const
        {
            return restarts_.load();
        }

        [[nodiscard]] std::uint64_t kills() const
        {
            return kills_.load();
        }

        [[nodiscard]] std::uint64_t cache_hits() const
        {
            return cache_hits_.load();
        }

        [[nodiscard]] std::uint64_t requests() const
        {
            return requests_.load();
        }

        [[nodiscard]] std::uint64_t indexed_files() const
        {
            return indexed_files_.load();
        }

      private:

        struct Slot
        {
            pal::Process proc;
            bool         busy   = false;
            bool         killed = false;
            std::string  label;
        };

        std::size_t acquire(std::string const& label)
        {
            std::unique_lock lk(mu_);
            std::size_t      idx = 0;
            cv_.wait(
                lk,
                [&]
                {
                    for (std::size_t i = 0; i < slots_.size(); ++i)
                    {
                        if (!slots_[i].busy)
                        {
                            idx = i;
                            return true;
                        }
                    }
                    return false;
                }
            );
            slots_[idx].busy   = true;
            slots_[idx].killed = false;
            slots_[idx].label  = label;
            return idx;
        }

        void release(std::size_t idx)
        {
            {
                std::scoped_lock lk(mu_);
                slots_[idx].busy = false;
                slots_[idx].label.clear();
            }
            cv_.notify_one();
        }

        void terminate_slot(std::size_t idx)
        {
            std::scoped_lock lk(mu_);
            slots_[idx].proc.terminate();
        }

        bool was_killed(std::size_t idx)
        {
            std::scoped_lock lk(mu_);
            return slots_[idx].killed;
        }

        bool ensure_started(std::size_t idx, std::string& err)
        {
            {
                std::scoped_lock lk(mu_);
                if (stopping_)
                {
                    err = "server is shutting down";
                    return false;
                }
                if (slots_[idx].proc.valid() && slots_[idx].proc.alive())
                {
                    return true;
                }
            }
            auto p = pal::Process::spawn(
                exe_,
                args_,
                pal::JobLimits{mem_limit_, true}
            );
            if (!p)
            {
                err = p.error.message;
                return false;
            }
            std::scoped_lock lk(mu_);
            if (stopping_ || slots_[idx].killed)
            {
                err = "worker startup cancelled";
                return false;
            }
            slots_[idx].proc = std::move(*p);
            return true;
        }

        Raw call(std::size_t idx, std::vector<std::byte> const& frame)
        {
            Raw         r;
            std::string err;
            if (!ensure_started(idx, err))
            {
                r.status = Status::SpawnFailed;
                r.error  = err;
                return r;
            }
            ++requests_;
            // Only the thread that owns the busy slot touches its pipes; kill()
            // is the sole cross-thread op.
            pal::Process& p = slots_[idx].proc;
            if (!p.write(frame))
            {
                r.status =
                    was_killed(idx) ? Status::TimedOut : Status::WorkerFailed;
                r.error = "worker pipe closed";
                if (r.status == Status::WorkerFailed)
                {
                    terminate_slot(idx);
                }
                return r;
            }
            auto fr = ipc::read_frame(
                [&](std::span<std::byte> b)
                {
                    return p.read_exact(b);
                }
            );
            if (!fr)
            {
                bool killed = was_killed(idx);
                r.status    = killed ? Status::TimedOut : Status::WorkerFailed;
                r.error = killed
                              ? "request exceeded hard timeout; worker killed"
                              : "worker crashed";
                terminate_slot(idx);
                return r;
            }
            if (fr->first == ipc::Type::Error)
            {
                ipc::Reader rd(fr->second);
                (void)rd.u64();
                r.status = Status::Rejected;  // worker survived; retrying the
                                              // same input would fail again
                r.error  = rd.str();
                return r;
            }
            r.type    = fr->first;
            r.payload = std::move(fr->second);
            return r;
        }

        std::string                exe_;
        std::vector<std::string>   args_;
        std::uint64_t              mem_limit_;
        mutable std::mutex         mu_;
        std::condition_variable    cv_;
        std::vector<Slot>          slots_;
        bool                       stopping_ = false;
        std::atomic<std::uint64_t> restarts_{0}, kills_{0}, cache_hits_{0},
            requests_{0}, indexed_files_{0};
    };

    // ── Documents ────────────────────────────────────────────────────────────

    struct Document
    {
        std::string   text;
        std::int64_t  version = 0;
        std::chrono::steady_clock::time_point edited{};
        std::uint64_t pushed_version =
            std::numeric_limits<std::uint64_t>::max();
    };

    // Applies one LSP incremental change in place. Returns false on an invalid
    // range.
    [[nodiscard]] inline bool apply_change(
        std::string&       text,
        json::Value const& change,
        PositionEncoding   enc
    )
    {
        auto const* t = change.find("text");
        if (!t || !t->is_string())
        {
            return false;
        }
        auto const* range = change.find("range");
        if (!range)
        {
            text = *t->as_string();
            return true;
        }
        auto pos = [&](json::Value const* p) -> std::optional<std::size_t>
        {
            if (!p || !p->is_object())
            {
                return std::nullopt;
            }
            auto const* l = p->find("line");
            auto const* c = p->find("character");
            if (!l || !c || !l->as_i64() || !c->as_i64() || *l->as_i64() < 0
                || *c->as_i64() < 0)
            {
                return std::nullopt;
            }
            return text::LineIndex(text).to_offset(
                text,
                Position{
                    static_cast<std::uint32_t>(*l->as_i64()),
                    static_cast<std::uint32_t>(*c->as_i64())
                },
                enc
            );
        };
        auto b = pos(range->find("start"));
        auto e = pos(range->find("end"));
        if (!b || !e || *b > *e || *e > text.size())
        {
            return false;
        }
        text.replace(*b, *e - *b, *t->as_string());
        return true;
    }

    // ── Server ───────────────────────────────────────────────────────────────

    class Server
    {
      public:

        Server(ServerOptions o, std::ostream& out)
            : opts_(std::move(o))
            , out_(out)
        {}

        ~Server()
        {
            stop_services();
        }

        // Reads LSP frames until exit. Returns the process exit code per the
        // LSP spec.
        int run(std::istream& in)
        {
            while (!exited_)
            {
                auto frame = proto::read_frame(in);
                if (!frame)
                {
                    break;
                }
                dispatch(*frame);
            }
            stop_services();
            return exit_code_;
        }

      private:

        enum class Life
        {
            PreInit,
            Initialized,
            Ready,
            ShutDown
        };

        void send(std::string const& body)
        {
            std::scoped_lock lk(out_mu_);
            proto::write_frame(out_, body);
        }

        void send_fail(
            std::optional<proto::RequestId> const& id,
            proto::ErrorCode                       c,
            std::string_view                       m
        )
        {
            send(proto::failure(id, c, m));
        }

        void log(int type, std::string_view msg)
        {
            json::Value p = json::Value::object();
            p.set("type", static_cast<std::int64_t>(type));
            p.set("message", msg);
            send(proto::notification("window/logMessage", std::move(p)));
        }

        static json::Value const* path(
            json::Value const&                      v,
            std::initializer_list<std::string_view> keys
        )
        {
            json::Value const* cur = &v;
            for (auto k : keys)
            {
                if (!cur || !cur->is_object())
                {
                    return nullptr;
                }
                cur = cur->find(k);
            }
            return cur;
        }

        void dispatch(std::string const& raw)
        {
            auto msg = proto::decode(raw);
            if (msg.kind == proto::Kind::Invalid)
            {
                send_fail(std::nullopt, msg.error, msg.detail);
                return;
            }
            if (msg.kind == proto::Kind::Response)
            {
                return;  // we send no server->client requests yet
            }

            bool is_req = msg.kind == proto::Kind::Request;
            if (msg.method == "exit")
            {
                exit_code_ = life_ == Life::ShutDown ? 0 : 1;
                exited_    = true;
                return;
            }
            if (msg.method == "initialize" && is_req)
            {
                on_initialize(msg);
                return;
            }
            if (life_ == Life::PreInit
                || (life_ == Life::Initialized && msg.method != "initialized"))
            {
                if (is_req)
                {
                    send_fail(
                        msg.id,
                        proto::ErrorCode::ServerNotInitialized,
                        "server not initialized"
                    );
                }
                return;
            }
            if (msg.method == "initialized")
            {
                life_ = Life::Ready;
                on_initialized();
                return;
            }
            if (msg.method == "shutdown" && is_req)
            {
                life_ = Life::ShutDown;
                stop_services();
                send(proto::response(*msg.id, json::Value(nullptr)));
                return;
            }
            if (life_ == Life::ShutDown)
            {
                if (is_req)
                {
                    send_fail(
                        msg.id,
                        proto::ErrorCode::InvalidRequest,
                        "server is shutting down"
                    );
                }
                return;
            }

            if (!is_req)
            {
                on_notification(msg);
                return;
            }
            on_request(msg);
        }

        // ── initialize ──
        void on_initialize(proto::Message const& msg)
        {
            if (life_ != Life::PreInit)
            {
                send_fail(
                    msg.id,
                    proto::ErrorCode::InvalidRequest,
                    "already initialized"
                );
                return;
            }

            // §11.1: prefer utf-8, fall back to utf-16.
            enc_ = PositionEncoding::Utf16;
            if (auto const* encs = path(
                    msg.params,
                    {"capabilities", "general", "positionEncodings"}
                );
                encs && encs->as_array())
            {
                for (auto const& e : *encs->as_array())
                {
                    if (e.as_string() && *e.as_string() == "utf-8")
                    {
                        enc_ = PositionEncoding::Utf8;
                    }
                }
            }

            client_pull_ =
                path(msg.params, {"capabilities", "textDocument", "diagnostic"})
                != nullptr;
            if (auto const* v = path(
                    msg.params,
                    {"capabilities",
                     "workspace",
                     "workspaceEdit",
                     "documentChanges"}
                );
                v && v->as_bool())
            {
                edit_document_changes_ = *v->as_bool();
            }
            edit_annotations_ = path(
                                    msg.params,
                                    {"capabilities",
                                     "workspace",
                                     "workspaceEdit",
                                     "changeAnnotationSupport"}
                                )
                                != nullptr;
            if (auto const* r = path(msg.params, {"rootUri"});
                r && r->as_string())
            {
                root_ = pal::uri_to_path(*r->as_string()).value_or("");
            }
            if (root_.empty())
            {
                if (auto const* wf = path(msg.params, {"workspaceFolders"});
                    wf && wf->as_array() && !wf->as_array()->empty())
                {
                    if (auto const* u = (*wf->as_array())[0].find("uri");
                        u && u->as_string())
                    {
                        root_ = pal::uri_to_path(*u->as_string()).value_or("");
                    }
                }
            }
            load_config();

            std::uint32_t n =
                opts_.workers ? opts_.workers
                              : config::resolve_workers(cfg_, pal::cpu_count());
            pool_ = std::make_unique<WorkerPool>(
                opts_.worker_exe,
                opts_.worker_args,
                n,
                std::uint64_t{cfg_.memory_budget_mb} * 1024 * 1024
            );
            sched_ = std::make_unique<sched::Scheduler>(
                n + 1,
                [this](sched::TaskId, std::string const& label)
                {
                    if (pool_)
                    {
                        pool_->kill_label(label);
                    }
                    log(2,
                        "analysis exceeded hard timeout, worker restarted: "
                            + label);
                }
            );

            json::Value sync = json::Value::object();
            sync.set("openClose", true);
            sync.set("change", static_cast<std::int64_t>(2));  // Incremental
            sync.set("save", json::Value(true));

            json::Value diag = json::Value::object();
            diag.set("identifier", "luna-ls");
            diag.set("interFileDependencies", true);
            diag.set("workspaceDiagnostics", false);

            json::Value cpp  = json::Value::object();
            json::Value exts = json::Value::array();
            exts.push_back("cpp/status");
            cpp.set("extensions", std::move(exts));
            json::Value experimental = json::Value::object();
            experimental.set("cpp", std::move(cpp));

            json::Value caps = json::Value::object();
            caps.set("positionEncoding", text::encoding_name(enc_));
            caps.set("textDocumentSync", std::move(sync));
            caps.set("diagnosticProvider", std::move(diag));
            auto kinds = json::Value::array();
            kinds.push_back("quickfix");
            auto actions = json::Value::object();
            actions.set("codeActionKinds", std::move(kinds));
            caps.set("codeActionProvider", std::move(actions));
            caps.set("hoverProvider", true);
            caps.set("definitionProvider", true);
            caps.set("referencesProvider", true);
            json::Value rename_opts = json::Value::object();
            rename_opts.set("prepareProvider", true);
            caps.set("renameProvider", std::move(rename_opts));
            json::Value sig_trig = json::Value::array();
            sig_trig.push_back("(");
            sig_trig.push_back(",");
            json::Value sig_retrig = json::Value::array();
            sig_retrig.push_back(",");
            json::Value sig = json::Value::object();
            sig.set("triggerCharacters", std::move(sig_trig));
            sig.set("retriggerCharacters", std::move(sig_retrig));
            caps.set("signatureHelpProvider", std::move(sig));
            json::Value trig = json::Value::array();
            trig.push_back(".");
            trig.push_back(":");
            trig.push_back(">");
            json::Value comp = json::Value::object();
            comp.set("triggerCharacters", std::move(trig));
            comp.set("resolveProvider", false);
            caps.set("completionProvider", std::move(comp));
            caps.set("experimental", std::move(experimental));

            json::Value info = json::Value::object();
            info.set("name", "Luna LS");
            info.set("version", "1.0.0");

            json::Value res = json::Value::object();
            res.set("capabilities", std::move(caps));
            res.set("serverInfo", std::move(info));
            life_ = Life::Initialized;
            send(proto::response(*msg.id, std::move(res)));
        }

        void on_initialized()
        {
            for (auto const& e : cfg_errors_)
            {
                log(2, ".luna-ls.toml: " + e);
            }
            warm_workers();
        }

        void load_config()
        {
            std::scoped_lock lock(cfg_mu_);
            cfg_ = config::Config{};
            cfg_errors_.clear();
            if (root_.empty())
            {
                return;
            }
            auto m = pal::MappedFile::open_read(
                (std::filesystem::path(root_) / ".luna-ls.toml").string()
            );
            if (!m)
            {
                m = pal::MappedFile::open_read(
                    (std::filesystem::path(root_) / ".cpp-ls.toml").string()
                );
            }
            if (!m)
            {
                return;  // optional file
            }
            auto r      = config::parse(m->text());
            cfg_        = std::move(r.config);
            cfg_errors_ = std::move(r.errors);
        }

        // ── notifications ──
        void on_notification(proto::Message const& msg)
        {
            auto const& m = msg.method;
            if (m == "textDocument/didOpen")
            {
                auto const* td = path(msg.params, {"textDocument"});
                if (!td)
                {
                    return;
                }
                auto const* u = td->find("uri");
                auto const* t = td->find("text");
                auto const* v = td->find("version");
                if (!u || !u->as_string() || !t || !t->as_string())
                {
                    return;
                }
                std::string uri = *u->as_string();
                {
                    std::scoped_lock lk(docs_mu_);
                    docs_[uri] = Document{
                        *t->as_string(),
                        v && v->as_i64() ? *v->as_i64() : 0
                    };
                }
                maybe_push(uri);
            }
            else if (m == "textDocument/didChange")
            {
                auto const* td = path(msg.params, {"textDocument"});
                auto const* ch = path(msg.params, {"contentChanges"});
                if (!td || !ch || !ch->as_array())
                {
                    return;
                }
                auto const* u = td->find("uri");
                auto const* v = td->find("version");
                if (!u || !u->as_string())
                {
                    return;
                }
                std::string uri = *u->as_string();
                {
                    std::scoped_lock lk(docs_mu_);
                    auto             it = docs_.find(uri);
                    if (it == docs_.end())
                    {
                        return;
                    }
                    std::string next = it->second.text;
                    for (auto const& c : *ch->as_array())
                    {
                        if (!apply_change(next, c, enc_))
                        {
                            log(1, "invalid didChange range for " + uri);
                            return;
                        }
                    }
                    it->second.text = std::move(next);
                    it->second.edited = std::chrono::steady_clock::now();
                    if (v && v->as_i64())
                    {
                        it->second.version = *v->as_i64();
                    }
                }
                last_edit_ = std::chrono::steady_clock::now();
                maybe_push(uri);
            }
            else if (m == "textDocument/didClose")
            {
                auto const* u = path(msg.params, {"textDocument", "uri"});
                if (!u || !u->as_string())
                {
                    return;
                }
                std::string uri = *u->as_string();
                {
                    std::scoped_lock lk(docs_mu_);
                    docs_.erase(uri);
                }
                if (use_push())
                {
                    json::Value p = json::Value::object();
                    p.set("uri", uri);
                    p.set("diagnostics", json::Value::array());
                    send(
                        proto::notification(
                            "textDocument/publishDiagnostics",
                            std::move(p)
                        )
                    );
                }
            }
            else if (m == "workspace/didChangeConfiguration")
            {
                load_config();
                for (auto const& e : cfg_errors_)
                {
                    log(2, ".luna-ls.toml: " + e);
                }
            }
            else if (m == "workspace/didChangeWatchedFiles")
            {
                if (auto const* ch = path(msg.params, {"changes"});
                    ch && ch->as_array())
                {
                    for (auto const& c : *ch->as_array())
                    {
                        if (auto const* u = c.find("uri");
                            u && u->as_string()
                            && (u->as_string()->ends_with(".luna-ls.toml")
                                || u->as_string()->ends_with(".cpp-ls.toml")))
                        {
                            load_config();
                            break;
                        }
                    }
                }
            }
            else if (m == "$/cancelRequest")
            {
                auto const* id = path(msg.params, {"id"});
                if (!id)
                {
                    return;
                }
                std::string      key = id->is_string() ? "s:" + *id->as_string()
                                       : id->as_number()
                                           ? "n:" + id->as_number()->raw
                                           : "";
                std::scoped_lock lk(pending_mu_);
                if (auto it = pending_.find(key); it != pending_.end())
                {
                    cancelled_.insert(key);
                    sched_->cancel(it->second);
                }
            }
            // didSave and unknown notifications are ignored per LSP.
        }

        // ── requests ──
        void on_request(proto::Message const& msg)
        {
            if (msg.method == "textDocument/diagnostic")
            {
                on_pull_diagnostic(msg);
                return;
            }
            if (msg.method == "textDocument/codeAction")
            {
                on_code_action(msg);
                return;
            }
            if (msg.method == "textDocument/hover")
            {
                on_navigation(msg, ipc::NavKind::Hover);
                return;
            }
            if (msg.method == "textDocument/definition")
            {
                on_navigation(msg, ipc::NavKind::Definition);
                return;
            }
            if (msg.method == "textDocument/completion")
            {
                on_navigation(msg, ipc::NavKind::Completion);
                return;
            }
            if (msg.method == "textDocument/signatureHelp")
            {
                on_navigation(msg, ipc::NavKind::SignatureHelp);
                return;
            }
            if (msg.method == "textDocument/references")
            {
                on_navigation(msg, ipc::NavKind::References);
                return;
            }
            if (msg.method == "textDocument/prepareRename")
            {
                on_navigation(msg, ipc::NavKind::PrepareRename);
                return;
            }
            if (msg.method == "textDocument/rename")
            {
                on_navigation(msg, ipc::NavKind::Rename);
                return;
            }
            if (msg.method == "cpp/status")
            {
                send(proto::response(*msg.id, status_json()));
                return;
            }
            send_fail(
                msg.id,
                proto::ErrorCode::MethodNotFound,
                "method not supported: " + msg.method
            );
        }

        [[nodiscard]] bool use_push() const
        {
            return opts_.force_push || !client_pull_;
        }

        [[nodiscard]] std::chrono::milliseconds debounce() const
        {
            // Adaptive (§12.2): fast typing => longer wait, bounded to [min,
            // max].
            auto since = std::chrono::steady_clock::now() - last_edit_;
            auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(since)
                    .count();
            auto d = ms < 60 ? opts_.debounce_max_ms : opts_.debounce_min_ms;
            return std::chrono::milliseconds(d);
        }

        struct Analysis
        {
            bool                     ok = false;
            std::string              error;
            proto::ErrorCode         code = proto::ErrorCode::InternalError;
            std::string              text;
            std::int64_t             version = 0;
            ipc::DiagnosticsResponse resp;
        };

        Analysis run_analysis(std::string const& uri, std::string const& label,
                              std::optional<text::Range> selection = {})
        {
            Analysis            a;
            ipc::AnalyzeRequest req;
            {
                std::scoped_lock lk(docs_mu_);
                auto             it = docs_.find(uri);
                if (it == docs_.end())
                {
                    a.error = "document not open";
                    a.code  = proto::ErrorCode::RequestFailed;
                    return a;
                }
                a.text = req.text = it->second.text;
                a.version = req.version = it->second.version;
            }
            if (selection)
            {
                text::LineIndex index(a.text);
                auto b = index.to_offset(a.text, selection->start, enc_);
                auto e = index.to_offset(a.text, selection->end, enc_);
                if (!b || !e || *b > *e)
                {
                    a.error = "invalid code action range";
                    a.code = proto::ErrorCode::InvalidParams;
                    return a;
                }
                req.quick_fixes = true;
                req.first = static_cast<std::uint32_t>(*b);
                req.last = static_cast<std::uint32_t>(*e);
            }
            req.id      = ++next_req_;
            req.uri     = uri;
            req.russian = opts_.language == "ru";
            {
                std::scoped_lock lock(cfg_mu_);
                req.module_paths = cfg_.module_paths;
                req.memory_mb = cfg_.memory_budget_mb;
                req.cpp29 = cfg_.standard == "c++29" || cfg_.standard == "c++2d";
                req.mode         = cfg_.latency_profile == "fast"     ? 1
                                   : cfg_.latency_profile == "parity" ? 3
                                                                      : 2;
            }
            for (auto const& dir : opts_.stdlib_dirs)
            {
                std::error_code ec;
                if (std::filesystem::is_regular_file(
                        std::filesystem::path(dir) / "std.ixx", ec))
                {
                    req.stdlib_dir = dir;
                    break;
                }
            }
            auto r = pool_->analyze(req, label);
            if (r.status != WorkerPool::Status::Ok)
            {
                a.error = r.error;
                a.code  = r.status == WorkerPool::Status::TimedOut
                              ? proto::ErrorCode::RequestFailed
                              : proto::ErrorCode::InternalError;
                return a;
            }
            {
                std::scoped_lock lock(docs_mu_);
                auto             it = docs_.find(uri);
                if (it == docs_.end() || it->second.version != a.version)
                {
                    a.error = "document changed during analysis";
                    a.code  = proto::ErrorCode::ContentModified;
                    return a;
                }
            }
            a.ok   = true;
            a.resp = std::move(r.diags);
            return a;
        }

        [[nodiscard]] json::Value to_lsp_diags(Analysis const& a) const
        {
            json::Value     arr = json::Value::array();
            text::LineIndex lines(a.text);
            for (auto const& d : a.resp.diags)
            {
                json::Value o = json::Value::object();
                o.set(
                    "range",
                    proto::range_to_json(lines.to_range(
                        a.text,
                        text::ByteRange{d.begin, d.end},
                        enc_
                    ))
                );
                o.set("severity", static_cast<std::int64_t>(d.severity));
                o.set("code", d.code);
                o.set("source", d.lint ? "luna-lint" : "luna-ls");
                o.set("message", d.message);
                arr.push_back(std::move(o));
            }
            return arr;
        }

        struct Rendered
        {
            bool             ok = false;
            json::Value      value;
            proto::ErrorCode code = proto::ErrorCode::InternalError;
            std::string      error;

            static Rendered success(json::Value v)
            {
                Rendered r;
                r.ok    = true;
                r.value = std::move(v);
                return r;
            }

            static Rendered failure(proto::ErrorCode c, std::string e)
            {
                Rendered r;
                r.code  = c;
                r.error = std::move(e);
                return r;
            }
        };

        // Runs `work` on the scheduler and answers the request with its
        // outcome. Superseded/cancelled/timed-out/failed tasks are mapped to
        // the right LSP error (§12.1).
        void submit_request(
            proto::Message const&                 msg,
            std::string                           label,
            sched::Priority                       prio,
            std::string                           supersede_key,
            std::uint32_t                         budget_ms,
            std::function<Rendered()>             work,
            std::chrono::steady_clock::time_point ready = {}
        )
        {
            auto id     = *msg.id;
            auto key    = id.map_key();
            auto result = std::make_shared<Rendered>();

            sched::TaskSpec t;
            t.priority      = prio;
            t.label         = std::move(label);
            t.supersede_key = std::move(supersede_key);
            t.budget        = std::chrono::milliseconds(budget_ms);
            t.run           = [work = std::move(work),
                               result,
                               ready](query::CancelToken const& tok)
            {
                tok.throw_if_requested();
                while (std::chrono::steady_clock::now() < ready)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    tok.throw_if_requested();
                }
                // A completed IPC call may have passed its soft budget.
                // The scheduler still checks cancellation, supersession and
                // the hard deadline before delivering this result.
                *result = work();
            };
            t.done = [this,
                      id,
                      key,
                      result](sched::Outcome o, std::string const& detail)
            {
                bool was_cancelled;
                {
                    std::scoped_lock lk(pending_mu_);
                    pending_.erase(key);
                    was_cancelled = cancelled_.erase(key) > 0;
                }
                switch (o)
                {
                    case sched::Outcome::Completed:
                        if (!result->ok)
                        {
                            send_fail(id, result->code, result->error);
                        }
                        else
                        {
                            send(proto::response(id, std::move(result->value)));
                        }
                        return;
                    case sched::Outcome::Cancelled:
                        send_fail(
                            id,
                            was_cancelled ? proto::ErrorCode::RequestCancelled
                                          : proto::ErrorCode::ContentModified,
                            "cancelled"
                        );
                        return;
                    case sched::Outcome::Superseded:
                        send_fail(
                            id,
                            proto::ErrorCode::ContentModified,
                            "superseded by a newer request"
                        );
                        return;
                    case sched::Outcome::TimedOut:
                        send_fail(
                            id,
                            proto::ErrorCode::RequestFailed,
                            "request timed out"
                        );
                        return;
                    case sched::Outcome::Failed:
                        send_fail(id, proto::ErrorCode::InternalError, detail);
                        return;
                }
            };
            {
                std::scoped_lock lk(pending_mu_);
                pending_[key] = 0;  // reserve before submit so an immediate
                                    // cancel is not lost
            }
            auto             tid = sched_->submit(std::move(t));
            std::scoped_lock lk(pending_mu_);
            if (auto it = pending_.find(key); it != pending_.end())
            {
                it->second = tid;
            }
        }

        void on_code_action(proto::Message const& msg)
        {
            auto point = [&](std::string_view key) -> std::optional<text::Position>
            {
                auto l = path(msg.params, {"range", key, "line"});
                auto c = path(msg.params, {"range", key, "character"});
                if (!l || !c || !l->as_i64() || !c->as_i64()
                    || !std::in_range<std::uint32_t>(*l->as_i64())
                    || !std::in_range<std::uint32_t>(*c->as_i64())) return {};
                return text::Position{static_cast<std::uint32_t>(*l->as_i64()),
                                      static_cast<std::uint32_t>(*c->as_i64())};
            };
            auto u = path(msg.params, {"textDocument", "uri"});
            auto start = point("start"), end = point("end");
            if (!u || !u->as_string() || !start || !end)
            {
                send_fail(msg.id, proto::ErrorCode::InvalidParams, "uri and range required");
                return;
            }
            if (auto only = path(msg.params, {"context", "only"}); only && only->as_array()
                && !std::ranges::any_of(*only->as_array(), [](auto const& value) {
                    return value.as_string() && *value.as_string() == "quickfix";
                }))
            {
                send(proto::response(*msg.id, json::Value::array()));
                return;
            }
            auto uri = *u->as_string();
            auto label = "fix:" + uri + "#" + msg.id->map_key();
            submit_request(msg, label, sched::Priority::P1Visible, "fix:" + uri,
                opts_.analysis_budget_ms, [this, uri, label, start, end]() -> Rendered
                {
                    auto a = run_analysis(uri, label, text::Range{*start, *end});
                    if (!a.ok) return Rendered::failure(a.code, a.error);
                    auto actions = json::Value::array();
                    auto diagnostics = to_lsp_diags(a);
                    text::LineIndex lines(a.text);
                    for (auto const& f : a.resp.fixes)
                    {
                        if (f.end > a.text.size()) continue;
                        auto edit = json::Value::object();
                        edit.set("range", proto::range_to_json(lines.to_range(
                            a.text, text::ByteRange{f.begin, f.end}, enc_)));
                        edit.set("newText", f.replacement);
                        auto edits = json::Value::array();
                        edits.push_back(std::move(edit));
                        auto workspace = json::Value::object();
                        if (edit_document_changes_)
                        {
                            auto doc = json::Value::object();
                            doc.set("uri", uri);
                            doc.set("version", a.version);
                            auto change = json::Value::object();
                            change.set("textDocument", std::move(doc));
                            change.set("edits", std::move(edits));
                            auto changes = json::Value::array();
                            changes.push_back(std::move(change));
                            workspace.set("documentChanges", std::move(changes));
                        }
                        else
                        {
                            auto changes = json::Value::object();
                            changes.set(uri, std::move(edits));
                            workspace.set("changes", std::move(changes));
                        }
                        auto action = json::Value::object();
                        auto ds = json::Value::array();
                        ds.push_back((*diagnostics.as_array())[f.diagnostic]);
                        action.set("diagnostics", std::move(ds));
                        action.set("edit", std::move(workspace));
                        action.set("kind", "quickfix");
                        bool ru = opts_.language == "ru";
                        auto old = a.text.substr(f.begin, f.end - f.begin);
                        action.set("title", f.replacement.empty()
                            ? (ru ? "Удалить «" + old + "»" : "Remove '" + old + "'")
                            : old.empty()
                            ? (ru ? "Вставить «" + f.replacement + "»" : "Insert '" + f.replacement + "'")
                            : (ru ? "Заменить «" + old + "» на «" + f.replacement + "»"
                                  : "Replace '" + old + "' with '" + f.replacement + "'"));
                        actions.push_back(std::move(action));
                    }
                    return Rendered::success(std::move(actions));
                });
        }

        void on_pull_diagnostic(proto::Message const& msg)
        {
            auto const* u = path(msg.params, {"textDocument", "uri"});
            if (!u || !u->as_string())
            {
                send_fail(
                    msg.id,
                    proto::ErrorCode::InvalidParams,
                    "textDocument.uri required"
                );
                return;
            }
            std::string uri   = *u->as_string();
            std::string label = "pull:" + uri + "#" + msg.id->map_key();
            // Coalesce pulls during typing before committing a worker.
            // Initial opens and idle cache hits do not wait.
            std::chrono::steady_clock::time_point ready{};
            {
                std::scoped_lock lock(docs_mu_);
                if (auto it = docs_.find(uri); it != docs_.end())
                {
                    ready = it->second.edited
                            + std::chrono::milliseconds(opts_.debounce_min_ms);
                }
            }
            submit_request(
                msg,
                label,
                sched::Priority::P1Visible,
                "diag:" + uri,
                opts_.analysis_budget_ms,
                [this, uri, label]() -> Rendered
                {
                    auto a = run_analysis(uri, label);
                    if (!a.ok)
                    {
                        return Rendered::failure(a.code, a.error);
                    }
                    json::Value rep = json::Value::object();
                    rep.set("kind", "full");
                    rep.set("items", to_lsp_diags(a));
                    return Rendered::success(std::move(rep));
                },
                ready
            );
        }

        // ── hover / definition / completion (§11.2, §11.4): P0, superseded by
        // the next request ──

        [[nodiscard]] std::vector<std::string> nav_roots() const
        {
            std::scoped_lock lock(cfg_mu_);
            std::vector<std::string> roots;
            auto                     add = [&](std::string r)
            {
                if (r.empty())
                {
                    return;
                }
                if (std::find(roots.begin(), roots.end(), r) == roots.end())
                {
                    roots.push_back(std::move(r));
                }
            };
            add(root_);
            for (auto const& m : cfg_.module_paths)
            {
                std::filesystem::path p(m);
                add((p.is_relative() && !root_.empty()
                         ? std::filesystem::path(root_) / p
                         : p)
                        .string());
            }
            for (auto const& d : opts_.stdlib_dirs)
            {
                add(d);
            }
            return roots;
        }

        void on_navigation(proto::Message const& msg, ipc::NavKind kind)
        {
            auto const* u = path(msg.params, {"textDocument", "uri"});
            auto const* l = path(msg.params, {"position", "line"});
            auto const* c = path(msg.params, {"position", "character"});
            if (!u || !u->as_string() || !l || !l->as_i64() || !c
                || !c->as_i64() || *l->as_i64() < 0 || *c->as_i64() < 0)
            {
                send_fail(
                    msg.id,
                    proto::ErrorCode::InvalidParams,
                    "textDocument.uri and position required"
                );
                return;
            }
            std::string uri          = *u->as_string();
            auto        line         = static_cast<std::uint32_t>(*l->as_i64());
            auto        ch           = static_cast<std::uint32_t>(*c->as_i64());
            bool        include_decl = true;
            if (auto const* d =
                    path(msg.params, {"context", "includeDeclaration"});
                d && d->as_bool())
            {
                include_decl = *d->as_bool();
            }
            std::string new_name;
            if (kind == ipc::NavKind::Rename)
            {
                auto const* n = path(msg.params, {"newName"});
                if (!n || !n->as_string())
                {
                    send_fail(
                        msg.id,
                        proto::ErrorCode::InvalidParams,
                        "newName required"
                    );
                    return;
                }
                new_name = *n->as_string();
            }
            bool        workspace = kind == ipc::NavKind::References
                                    || kind == ipc::NavKind::Rename;
            std::string label =
                std::format("nav:{}:{}#{}", msg.method, uri, msg.id->map_key());
            submit_request(
                msg,
                label,
                workspace ? sched::Priority::P3Workspace
                          : sched::Priority::P0Interactive,
                "nav:" + msg.method + ":" + uri,
                workspace ? opts_.workspace_budget_ms : opts_.nav_budget_ms,
                [this, uri, line, ch, kind, label, include_decl, new_name]()
                    -> Rendered
                {
                    ipc::NavRequest req;
                    {
                        std::scoped_lock lk(docs_mu_);
                        auto             it = docs_.find(uri);
                        if (it == docs_.end())
                        {
                            return Rendered::failure(
                                proto::ErrorCode::RequestFailed,
                                "document not open"
                            );
                        }
                        req.text    = it->second.text;
                        req.version = it->second.version;
                        for (auto const& [k, _] : docs_)
                        {
                            req.open_uris.push_back(k);
                        }
                    }
                    req.id                    = ++next_req_;
                    req.kind                  = kind;
                    req.uri                   = uri;
                    req.line                  = line;
                    req.character             = ch;
                    req.utf8                  = enc_ == PositionEncoding::Utf8;
                    req.russian               = opts_.language == "ru";
                    req.auto_import           = true;
                    req.roots                 = nav_roots();
                    req.readonly_roots        = opts_.stdlib_dirs;
                    req.include_declaration   = include_decl;
                    req.new_name              = new_name;
                    req.edit_document_changes = edit_document_changes_;
                    req.edit_annotations      = edit_annotations_;
                    auto r                    = pool_->navigate(req, label);
                    if (r.status == WorkerPool::Status::Rejected)
                    {
                        return Rendered::failure(
                            proto::ErrorCode::RequestFailed,
                            r.error
                        );
                    }
                    if (r.status != WorkerPool::Status::Ok)
                    {
                        return Rendered::failure(
                            r.status == WorkerPool::Status::TimedOut
                                ? proto::ErrorCode::RequestFailed
                                : proto::ErrorCode::InternalError,
                            r.error
                        );
                    }
                    if (r.nav.refused)
                    {
                        return Rendered::failure(
                            proto::ErrorCode::RequestFailed,
                            r.nav.result_json
                        );
                    }
                    auto parsed = json::parse(r.nav.result_json);
                    if (!parsed)
                    {
                        return Rendered::failure(
                            proto::ErrorCode::InternalError,
                            "worker returned invalid JSON"
                        );
                    }
                    return Rendered::success(std::move(*parsed.value));
                }
            );
        }

        // acquire() prefers the first free slot. Warm one index and leave
        // capacity for diagnostics instead of scanning every root N times.
        void warm_workers()
        {
            auto roots = nav_roots();
            if (!sched_ || !pool_ || roots.empty() || pool_->size() == 1)
            {
                return;
            }
            sched::TaskSpec t;
            t.priority = sched::Priority::P4Background;
            t.label    = "warm";
            t.budget   = std::chrono::milliseconds(opts_.workspace_budget_ms);
            t.run =
                [this, roots = std::move(roots)](query::CancelToken const& tok)
            {
                tok.throw_if_requested();
                ipc::NavRequest req;
                req.id    = ++next_req_;
                req.kind  = ipc::NavKind::Warm;
                req.roots = roots;
                (void)pool_->navigate(req, "warm");
            };
            sched_->submit(std::move(t));
        }

        // Push fallback (§11.2): debounced, superseded by the next edit.
        void maybe_push(std::string const& uri)
        {
            if (!use_push() || !sched_)
            {
                return;
            }
            std::int64_t ver;
            {
                std::scoped_lock lk(docs_mu_);
                auto             it = docs_.find(uri);
                if (it == docs_.end())
                {
                    return;
                }
                ver = it->second.version;
            }
            auto            wait  = debounce();
            std::string     label = std::format("push:{}@{}", uri, ver);
            sched::TaskSpec t;
            t.priority      = sched::Priority::P1Visible;
            t.label         = label;
            t.supersede_key = "push:" + uri;
            t.budget = std::chrono::milliseconds(opts_.analysis_budget_ms);
            t.run    = [this, uri, label, wait](query::CancelToken const& tok)
            {
                for (auto left = wait; left.count() > 0;
                     left -= std::chrono::milliseconds(5))
                {
                    tok.throw_if_requested();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                auto a = run_analysis(uri, label);
                tok.throw_if_requested();
                if (!a.ok)
                {
                    log(1, "analysis failed for " + uri + ": " + a.error);
                    return;
                }
                json::Value p = json::Value::object();
                p.set("uri", uri);
                p.set("version", a.version);
                p.set("diagnostics", to_lsp_diags(a));
                send(
                    proto::notification(
                        "textDocument/publishDiagnostics",
                        std::move(p)
                    )
                );
            };
            sched_->submit(std::move(t));
        }

        [[nodiscard]] json::Value status_json()
        {
            json::Value s = json::Value::object();
            s.set(
                "workers",
                static_cast<std::int64_t>(pool_ ? pool_->size() : 0)
            );
            s.set(
                "workersAlive",
                static_cast<std::int64_t>(pool_ ? pool_->alive() : 0)
            );
            s.set(
                "workerRestarts",
                static_cast<std::int64_t>(pool_ ? pool_->restarts() : 0)
            );
            s.set(
                "workerKills",
                static_cast<std::int64_t>(pool_ ? pool_->kills() : 0)
            );
            s.set(
                "analysisRequests",
                static_cast<std::int64_t>(pool_ ? pool_->requests() : 0)
            );
            s.set(
                "indexedFiles",
                static_cast<std::int64_t>(pool_ ? pool_->indexed_files() : 0)
            );
            s.set(
                "analysisCacheHits",
                static_cast<std::int64_t>(pool_ ? pool_->cache_hits() : 0)
            );
            {
                std::scoped_lock lk(docs_mu_);
                s.set("openDocuments", static_cast<std::int64_t>(docs_.size()));
            }
            if (sched_)
            {
                auto        c = sched_->counters();
                json::Value q = json::Value::object();
                q.set("submitted", static_cast<std::int64_t>(c.submitted));
                q.set("completed", static_cast<std::int64_t>(c.completed));
                q.set("cancelled", static_cast<std::int64_t>(c.cancelled));
                q.set("superseded", static_cast<std::int64_t>(c.superseded));
                q.set("failed", static_cast<std::int64_t>(c.failed));
                q.set("timedOut", static_cast<std::int64_t>(c.timed_out));
                s.set("tasks", std::move(q));
            }
            s.set("positionEncoding", text::encoding_name(enc_));
            s.set("latencyProfile", cfg_.latency_profile);
            s.set(
                "memoryBudgetMB",
                static_cast<std::int64_t>(cfg_.memory_budget_mb)
            );
            s.set(
                "text",
                pool_ ? std::format(
                            "workers {}/{}, restarts {}",
                            pool_->alive(),
                            pool_->size(),
                            pool_->restarts()
                        )
                      : std::string("not started")
            );
            return s;
        }

        void stop_services()
        {
            // Pool first: killing workers unblocks tasks stuck in a pipe read,
            // so the scheduler can join.
            if (pool_)
            {
                pool_->shutdown();
            }
            if (sched_)
            {
                sched_->shutdown();
            }
        }

        ServerOptions            opts_;
        std::ostream&            out_;
        std::mutex               out_mu_;
        Life                     life_        = Life::PreInit;
        bool                     exited_      = false;
        int                      exit_code_   = 1;
        PositionEncoding         enc_         = PositionEncoding::Utf16;
        bool                     client_pull_ = false;
        bool                     edit_document_changes_ = false;
        bool                     edit_annotations_      = false;
        std::string              root_;
        mutable std::mutex       cfg_mu_;
        config::Config           cfg_;
        std::vector<std::string> cfg_errors_;

        std::mutex                                docs_mu_;
        std::unordered_map<std::string, Document> docs_;
        std::chrono::steady_clock::time_point     last_edit_{};
        std::atomic<std::uint64_t>                next_req_{0};

        std::mutex                                     pending_mu_;
        std::unordered_map<std::string, sched::TaskId> pending_;
        std::unordered_set<std::string>                cancelled_;

        std::unique_ptr<WorkerPool>       pool_;
        std::unique_ptr<sched::Scheduler> sched_;
    };

}  // namespace cppls::front
