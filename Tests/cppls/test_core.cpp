import std;
import cppls.query;
import cppls.sched;
import cppls.config;
import cppls.pal;

namespace
{

    int failures = 0;

    void check(bool cond, char const* msg)
    {
        if (!cond)
        {
            std::println("FAIL [cppls]: {}", msg);
            ++failures;
        }
    }

    using namespace std::chrono_literals;

    // ── query engine ─────────────────────────────────────────────────────────

    void test_query_memo_and_early_cutoff()
    {
        using namespace cppls::query;
        Db db;
        db.set_input<std::string>("src", "int x = 1;  // a");

        int  token_runs = 0, count_runs = 0;
        auto tokens = [&](Db& d)
        {
            ++token_runs;
            // "tokens" ignore comments: a comment-only edit yields identical
            // output.
            std::string s = d.input<std::string>("src");
            if (auto p = s.find("//"); p != std::string::npos)
            {
                s.resize(p);
            }
            return s;
        };
        auto count = [&](Db& d)
        {
            ++count_runs;
            return static_cast<std::int64_t>(
                d.get<std::string>("tokens", tokens).size()
            );
        };

        check(db.get<std::int64_t>("count", count) == 12, "count computed");
        check(token_runs == 1 && count_runs == 1, "each query ran once");
        db.get<std::int64_t>("count", count);
        check(token_runs == 1 && count_runs == 1, "memo hit in same revision");

        // Comment-only edit: input changes, `tokens` recomputes to the same
        // value, `count` must NOT recompute (early cutoff, RFC 6.1).
        db.set_input<std::string>("src", "int x = 1;  // b");
        check(
            db.get<std::int64_t>("count", count) == 12,
            "count after comment edit"
        );
        check(token_runs == 2, "tokens recomputed");
        check(count_runs == 1, "early cutoff: dependent not recomputed");
        check(db.stats().early_cutoff == 1, "early cutoff counted");

        db.set_input<std::string>("src", "int x = 100;");
        check(
            db.get<std::int64_t>("count", count) == 12,
            "count after real edit"
        );
        check(count_runs == 2, "dependent recomputed after real change");

        check(
            !db.set_input<std::string>("src", "int x = 100;"),
            "identical input does not bump revision"
        );
    }

    void test_query_cycle_and_cancel()
    {
        using namespace cppls::query;
        Db                      db;
        std::function<int(Db&)> a, b;
        a = [&](Db& d)
        {
            return d.get<int>("b", b) + 1;
        };
        b = [&](Db& d)
        {
            return d.get<int>("a", a) + 1;
        };
        bool cyc = false;
        try
        {
            db.get<int>("a", a);
        }
        catch (CycleError const&)
        {
            cyc = true;
        }
        check(cyc, "cycle detected");

        CancelToken tok;
        Db          db2(tok);
        tok.request();
        bool cancelled = false;
        try
        {
            db2.get<int>(
                "x",
                [](Db&)
                {
                    return 1;
                }
            );
        }
        catch (Cancelled const&)
        {
            cancelled = true;
        }
        check(cancelled, "cancelled token aborts query");
    }

    // ── scheduler ────────────────────────────────────────────────────────────

    void test_scheduler_priority_and_supersede()
    {
        using namespace cppls::sched;
        Scheduler                s(1);
        std::mutex               m;
        std::vector<std::string> order;
        std::promise<void>       gate;
        auto                     gate_f = gate.get_future().share();

        // Occupy the single worker so later submissions queue up.
        s.submit(
            {.priority = Priority::P2Document,
             .label    = "blocker",
             .run      = [&](auto const&)
             {
                 gate_f.wait();
             }}
        );
        std::this_thread::sleep_for(50ms);

        auto push = [&](std::string n)
        {
            return [&, n](auto const&)
            {
                std::scoped_lock l(m);
                order.push_back(n);
            };
        };
        s.submit(
            {.priority = Priority::P4Background,
             .label    = "bg",
             .run      = push("bg")}
        );
        s.submit(
            {.priority = Priority::P3Workspace,
             .label    = "ws",
             .run      = push("ws")}
        );
        s.submit(
            {.priority = Priority::P1Visible,
             .label    = "vis",
             .run      = push("vis")}
        );
        s.submit(
            {.priority = Priority::P0Interactive,
             .label    = "kbd",
             .run      = push("kbd")}
        );

        Outcome sup = Outcome::Completed;
        s.submit(
            {.priority      = Priority::P1Visible,
             .label         = "diag1",
             .supersede_key = "doc:a",
             .run           = push("diag1"),
             .done          = [&](Outcome o, std::string const&)
             {
                 sup = o;
             }}
        );
        s.submit(
            {.priority      = Priority::P1Visible,
             .label         = "diag2",
             .supersede_key = "doc:a",
             .run           = push("diag2")}
        );

        gate.set_value();
        s.wait_idle();

        check(
            sup == Outcome::Superseded,
            "older task with same key superseded"
        );
        std::string joined;
        for (auto& o : order)
        {
            joined += o + ",";
        }
        if (joined != "kbd,vis,diag2,ws,bg,")
        {
            std::println("order was: {}", joined);
        }
        check(joined == "kbd,vis,diag2,ws,bg,", "priority order P0<P1<P3<P4");
    }

    void test_scheduler_failure_isolated_and_watchdog()
    {
        using namespace cppls::sched;
        std::atomic<int> hard{0};
        Scheduler        s(
            2,
            [&](TaskId, std::string const&)
            {
                ++hard;
            }
        );

        Outcome fail_out = Outcome::Completed;
        s.submit(
            {.priority = Priority::P1Visible,
             .label    = "boom",
             .run =
                 [](auto const&)
             {
                 throw std::runtime_error("analysis crashed");
             },
             .done =
                 [&](Outcome o, std::string const&)
             {
                 fail_out = o;
             }}
        );
        s.wait_idle();
        check(
            fail_out == Outcome::Failed,
            "G7: throwing task reports Failed, scheduler survives"
        );

        Outcome ok_out = Outcome::Failed;
        s.submit(
            {.priority = Priority::P0Interactive,
             .label    = "after",
             .run =
                 [](auto const&)
             {
             },
             .done =
                 [&](Outcome o, std::string const&)
             {
                 ok_out = o;
             }}
        );
        s.wait_idle();
        check(ok_out == Outcome::Completed, "scheduler usable after failure");

        // A task that ignores its token past 3x budget triggers the
        // hard-timeout callback.
        std::atomic<bool> release{false};
        Outcome           to_out = Outcome::Completed;
        s.submit(
            {.priority = Priority::P0Interactive,
             .label    = "stuck",
             .budget   = 40ms,
             .run =
                 [&](auto const&)
             {
                 while (!release)
                 {
                     std::this_thread::sleep_for(5ms);
                 }
             },
             .done =
                 [&](Outcome o, std::string const&)
             {
                 to_out = o;
             }}
        );
        for (int i = 0; i < 100 && hard == 0; ++i)
        {
            std::this_thread::sleep_for(10ms);
        }
        check(hard == 1, "watchdog fired hard timeout");
        release = true;
        s.wait_idle();
        check(to_out == Outcome::TimedOut, "stuck task resolved as TimedOut");
    }

    void test_scheduler_cooperative_cancel()
    {
        using namespace cppls::sched;
        Scheduler         s(1);
        std::atomic<bool> started{false};
        Outcome           out = Outcome::Completed;
        auto              id  = s.submit(
            {.priority = Priority::P3Workspace,
             .label    = "refs",
             .run =
                 [&](cppls::query::CancelToken const& t)
             {
                 started = true;
                 for (;;)
                 {
                     t.throw_if_requested();
                     std::this_thread::sleep_for(2ms);
                 }
             },
             .done =
                 [&](Outcome o, std::string const&)
             {
                 out = o;
             }}
        );
        while (!started)
        {
            std::this_thread::sleep_for(1ms);
        }
        s.cancel(id);
        s.wait_idle();
        check(
            out == Outcome::Cancelled,
            "$/cancelRequest stops a running task cooperatively"
        );
    }

    // ── config ───────────────────────────────────────────────────────────────

    void test_config()
    {
        using namespace cppls::config;
        auto r = parse(R"(
# .luna-ls.toml
[server]
workers = "auto"            # processes
memoryBudgetMB = 2048
latencyProfile = "fast"

[language]
standard = "c++26"
experimental.cpp29 = ["pattern-matching", "contracts-ext"]

[constexpr]
stepLimit = 50_000_000
timeLimitMs = 300

[completion]
ml = false

[trust]
runBuildScripts = "never"
)");
        check(r.errors.empty(), "valid config has no errors");
        check(r.config.memory_budget_mb == 2048, "memoryBudgetMB");
        check(r.config.latency_profile == "fast", "latencyProfile");
        check(
            r.config.experimental_cpp29.size() == 2
                && r.config.experimental_cpp29[1] == "contracts-ext",
            "array"
        );
        check(
            r.config.constexpr_step_limit == 50'000'000,
            "underscore integer"
        );
        check(
            !r.config.completion_ml && r.config.run_build_scripts == "never",
            "bool/enum"
        );
        check(
            resolve_workers(r.config, 16) == 2
                && resolve_workers(r.config, 2) == 1,
            "automatic pool bounds"
        );

        auto bad = parse(
            "[server]\nlatencyProfile = \"warp\"\nnope = 1\n[build]\nprovider "
            "= 5\n"
        );
        check(
            bad.errors.size() == 3,
            "three errors reported, parsing continues"
        );
        check(
            bad.config.latency_profile == "balanced",
            "invalid enum falls back to default"
        );
    }

    // ── PAL ──────────────────────────────────────────────────────────────────

    void test_pal_uri()
    {
        using namespace cppls::pal;
        check(
            uri_to_path("file:///c%3A/proj/a%20b.cpp").value_or("")
                == "C:\\proj\\a b.cpp",
            "uri -> windows path"
        );
        check(
            path_to_uri("C:\\proj\\a b.cpp") == "file:///c%3A/proj/a%20b.cpp",
            "windows path -> uri (VS Code form)"
        );
        check(
            uri_to_path(path_to_uri("D:\\x\\Тест.cpp")).value_or("")
                == "D:\\x\\Тест.cpp",
            "utf-8 roundtrip"
        );
        check(!uri_to_path("untitled:1"), "non-file uri rejected");
        check(
            path_key("C:/Proj/A.cpp") == path_key("c:\\proj\\a.CPP"),
            "case-insensitive key on Windows"
        );
    }

    void test_pal_mmap_and_atomic_publish()
    {
        using namespace cppls::pal;
        auto dir = std::filesystem::temp_directory_path() / "cppls_pal_test";
        std::filesystem::remove_all(dir);
        auto path = (dir / "shard.bin").string();

        std::string a = "shard-v1";
        check(!publish_atomic(path, std::as_bytes(std::span(a))), "publish v1");
        auto m1 = MappedFile::open_read(path);
        check(bool(m1) && m1->text() == "shard-v1", "mmap reads v1");

        // Replace while v1 is still mapped: must not be blocked
        // (FILE_SHARE_DELETE).
        std::string b = "shard-v2-longer";
        check(
            !publish_atomic(path, std::as_bytes(std::span(b))),
            "atomic replace under live mapping"
        );
        check(m1->text() == "shard-v1", "old mapping keeps old snapshot");
        auto m2 = MappedFile::open_read(path);
        check(
            bool(m2) && m2->text() == "shard-v2-longer",
            "new mapping sees v2"
        );
        check(
            !MappedFile::open_read((dir / "nope").string()),
            "missing file reported"
        );
        m1->close();
        m2->close();
        std::filesystem::remove_all(dir);
    }

    void test_pal_watcher()
    {
        using namespace cppls::pal;
        auto dir = std::filesystem::temp_directory_path() / "cppls_watch_test";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        std::atomic<int> hits{0};
        FileWatcher      w;
        auto             err = w.start(
            dir.string(),
            [&](FileEvent const& e)
            {
                if (e.path.find("watched.cpp") != std::string::npos)
                {
                    ++hits;
                }
            }
        );
        if (err.code == Errc::Unsupported)
        {
            std::filesystem::remove_all(dir);
            return;
        }
        check(!err, "watcher started");
        std::this_thread::sleep_for(100ms);
        {
            std::ofstream f(dir / "watched.cpp");
            f << "module a;";
        }
        for (int i = 0; i < 100 && hits == 0; ++i)
        {
            std::this_thread::sleep_for(20ms);
        }
        check(hits > 0, "file event delivered");
        w.stop();
        std::filesystem::remove_all(dir);
    }

}  // namespace

int main()
{
    test_query_memo_and_early_cutoff();
    test_query_cycle_and_cancel();
    test_scheduler_priority_and_supersede();
    test_scheduler_failure_isolated_and_watchdog();
    test_scheduler_cooperative_cancel();
    test_config();
    test_pal_uri();
    test_pal_mmap_and_atomic_publish();
    test_pal_watcher();
    if (failures)
    {
        std::println("cppls core tests FAILED ({} failures)", failures);
        return 1;
    }
    std::println("cppls core tests PASSED");
    return 0;
}
