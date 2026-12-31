// RFC-0001 §12: priority scheduler with cancellation, supersession and a
// watchdog that fires when a task exceeds hardTimeout (3x budget by default).
export module cppls.sched;

import std;
import cppls.query;

export namespace cppls::sched
{

    using Clock = std::chrono::steady_clock;

    enum class Priority : std::uint8_t
    {
        P0Interactive = 0,  // completion, signatureHelp, hover, onType
        P1Visible     = 1,  // semantic tokens, visible diagnostics, inlay
        P2Document    = 2,  // full diagnostics, code lens
        P3Workspace   = 3,  // references, rename, symbol
        P4Background  = 4,  // indexing, BMI, warm-up
    };

    inline constexpr std::size_t kPriorityCount = 5;

    [[nodiscard]] constexpr std::chrono::milliseconds default_budget(
        Priority p
    ) noexcept
    {
        switch (p)
        {
            case Priority::P0Interactive:
                return std::chrono::milliseconds(200);
            case Priority::P1Visible:
                return std::chrono::milliseconds(400);
            case Priority::P2Document:
                return std::chrono::milliseconds(3000);
            case Priority::P3Workspace:
                return std::chrono::milliseconds(30'000);
            case Priority::P4Background:
                return std::chrono::milliseconds(0);  // no hard budget
        }
        return std::chrono::milliseconds(0);
    }

    enum class Outcome : std::uint8_t
    {
        Completed,
        Cancelled,
        Superseded,
        Failed,
        TimedOut
    };

    using TaskId = std::uint64_t;

    struct TaskSpec
    {
        Priority    priority = Priority::P2Document;
        std::string label;
        // Tasks sharing a non-empty key supersede each other: the older one is
        // cancelled (P0: "cancelled by next keystroke", P1: "replaced by new
        // version").
        std::string               supersede_key;
        std::chrono::milliseconds budget{-1};  // -1 = default_budget(priority)
        std::function<void(query::CancelToken const&)> run;
        std::function<void(Outcome, std::string const&)>
            done;  // always called exactly once
    };

    struct Counters
    {
        std::uint64_t submitted = 0, completed = 0, cancelled = 0,
                      superseded = 0, failed = 0, timed_out = 0;
    };

    class Scheduler
    {
      public:

        // `on_hard_timeout(id, label)` lets the owner kill an unresponsive
        // worker (§12.3).
        explicit Scheduler(
            std::size_t                                     threads,
            std::function<void(TaskId, std::string const&)> on_hard_timeout =
                {},
            double hard_timeout_factor = 3.0
        )
            : on_hard_timeout_(std::move(on_hard_timeout))
            , factor_(hard_timeout_factor)
        {
            if (threads == 0)
            {
                threads = 1;
            }
            for (std::size_t i = 0; i < threads; ++i)
            {
                workers_.emplace_back(
                    [this]
                    {
                        worker_loop();
                    }
                );
            }
            watchdog_ = std::thread(
                [this]
                {
                    watchdog_loop();
                }
            );
        }

        Scheduler(Scheduler const&)            = delete;
        Scheduler& operator=(Scheduler const&) = delete;

        ~Scheduler()
        {
            shutdown();
        }

        TaskId submit(TaskSpec spec)
        {
            auto t  = std::make_shared<Task>();
            t->spec = std::move(spec);
            if (t->spec.budget.count() < 0)
            {
                t->spec.budget = default_budget(t->spec.priority);
            }
            std::vector<std::shared_ptr<Task>> superseded;
            {
                std::scoped_lock lk(mu_);
                if (stopping_)
                {
                    finish_unlocked_later(
                        t,
                        Outcome::Cancelled,
                        "scheduler stopped"
                    );
                    return 0;
                }
                t->id = ++next_id_;
                ++counters_.submitted;
                if (!t->spec.supersede_key.empty())
                {
                    for (auto& [id, other] : live_)
                    {
                        if (other->spec.supersede_key == t->spec.supersede_key
                            && other->spec.priority == t->spec.priority
                            && !other->finished.load())
                        {
                            other->superseded = true;
                            other->token.request();
                            superseded.push_back(other);
                        }
                    }
                }
                live_[t->id] = t;
                queues_[static_cast<std::size_t>(t->spec.priority)].push_back(
                    t
                );
            }
            cv_.notify_one();
            // Queued (not yet running) superseded tasks are resolved by the
            // worker when popped.
            return t->id;
        }

        bool cancel(TaskId id)
        {
            std::shared_ptr<Task> t;
            {
                std::scoped_lock lk(mu_);
                auto             it = live_.find(id);
                if (it == live_.end())
                {
                    return false;
                }
                t = it->second;
            }
            t->cancelled = true;
            t->token.request();
            return true;
        }

        [[nodiscard]] Counters counters() const
        {
            std::scoped_lock lk(mu_);
            return counters_;
        }

        [[nodiscard]] std::size_t pending(Priority p) const
        {
            std::scoped_lock lk(mu_);
            return queues_[static_cast<std::size_t>(p)].size();
        }

        void wait_idle()
        {
            std::unique_lock lk(mu_);
            idle_cv_.wait(
                lk,
                [this]
                {
                    return live_.empty();
                }
            );
        }

        void shutdown()
        {
            {
                std::scoped_lock lk(mu_);
                if (stopping_)
                {
                    return;
                }
                stopping_ = true;
                for (auto& [id, t] : live_)
                {
                    t->token.request();
                }
            }
            cv_.notify_all();
            wd_cv_.notify_all();
            for (auto& w : workers_)
            {
                if (w.joinable())
                {
                    w.join();
                }
            }
            if (watchdog_.joinable())
            {
                watchdog_.join();
            }
            // Resolve anything still queued.
            std::vector<std::shared_ptr<Task>> rest;
            {
                std::scoped_lock lk(mu_);
                for (auto& q : queues_)
                {
                    for (auto& t : q)
                    {
                        rest.push_back(t);
                    }
                    q.clear();
                }
                live_.clear();
            }
            for (auto& t : rest)
            {
                finish(t, Outcome::Cancelled, "scheduler stopped");
            }
            idle_cv_.notify_all();
        }

      private:

        struct Task
        {
            TaskId             id = 0;
            TaskSpec           spec;
            query::CancelToken token;
            std::atomic<bool>  cancelled{false};
            std::atomic<bool>  superseded{false};
            std::atomic<bool>  finished{false};
            std::atomic<bool>  hard_fired{false};
            Clock::time_point  started{};
            std::atomic<bool>  running{false};
        };

        // P4 yields while any of P0..P2 is queued or running.
        [[nodiscard]] bool foreground_busy_unlocked() const
        {
            for (std::size_t i = 0;
                 i <= static_cast<std::size_t>(Priority::P2Document);
                 ++i)
            {
                if (!queues_[i].empty() || running_by_class_[i] > 0)
                {
                    return true;
                }
            }
            return false;
        }

        std::shared_ptr<Task> pop_unlocked()
        {
            for (std::size_t i = 0; i < kPriorityCount; ++i)
            {
                if (i == static_cast<std::size_t>(Priority::P4Background)
                    && foreground_busy_unlocked())
                {
                    break;
                }
                auto& q = queues_[i];
                if (q.empty())
                {
                    continue;
                }
                // P0: newest first (latest keystroke matters most); others
                // FIFO.
                std::shared_ptr<Task> t;
                if (i == 0)
                {
                    t = std::move(q.back());
                    q.pop_back();
                }
                else
                {
                    t = std::move(q.front());
                    q.pop_front();
                }
                return t;
            }
            return nullptr;
        }

        void worker_loop()
        {
            for (;;)
            {
                std::shared_ptr<Task> t;
                {
                    std::unique_lock lk(mu_);
                    cv_.wait(
                        lk,
                        [&]
                        {
                            if (stopping_)
                            {
                                return true;
                            }
                            for (std::size_t i = 0; i < kPriorityCount; ++i)
                            {
                                if (queues_[i].empty())
                                {
                                    continue;
                                }
                                if (i
                                        == static_cast<std::size_t>(
                                            Priority::P4Background
                                        )
                                    && foreground_busy_unlocked())
                                {
                                    continue;
                                }
                                return true;
                            }
                            return false;
                        }
                    );
                    if (stopping_)
                    {
                        return;
                    }
                    t = pop_unlocked();
                    if (!t)
                    {
                        continue;
                    }
                    ++running_by_class_[static_cast<std::size_t>(
                        t->spec.priority
                    )];
                }
                run_task(t);
                {
                    std::scoped_lock lk(mu_);
                    --running_by_class_[static_cast<std::size_t>(
                        t->spec.priority
                    )];
                }
                cv_.notify_all();  // a finished foreground task may unblock P4
            }
        }

        void run_task(std::shared_ptr<Task> const& t)
        {
            if (t->superseded)
            {
                finish(t, Outcome::Superseded, {});
                return;
            }
            if (t->cancelled.load() || t->token.requested())
            {
                finish(t, Outcome::Cancelled, {});
                return;
            }
            {
                std::scoped_lock lk(wd_mu_);
                t->started = Clock::now();
                t->running = true;
                running_set_.push_back(t);
            }
            wd_cv_.notify_all();
            Outcome     out = Outcome::Completed;
            std::string detail;
            try
            {
                t->spec.run(t->token);
                if (t->hard_fired.load())
                {
                    out = Outcome::TimedOut;
                }
                else if (t->superseded)
                {
                    out = Outcome::Superseded;
                }
                else if (t->cancelled.load())
                {
                    out = Outcome::Cancelled;
                }
            }
            catch (query::Cancelled const&)
            {
                out = t->hard_fired.load() ? Outcome::TimedOut
                      : t->superseded      ? Outcome::Superseded
                                           : Outcome::Cancelled;
            }
            catch (std::exception const& e)
            {
                out    = Outcome::Failed;  // G7: a failing task never takes the
                                           // session down
                detail = e.what();
            }
            catch (...)
            {
                out    = Outcome::Failed;
                detail = "unknown exception";
            }
            {
                std::scoped_lock lk(wd_mu_);
                t->running = false;
                std::erase(running_set_, t);
            }
            finish(t, out, detail);
        }

        void finish(
            std::shared_ptr<Task> const& t,
            Outcome                      out,
            std::string const&           detail
        )
        {
            if (t->finished.exchange(true))
            {
                return;
            }
            {
                std::scoped_lock lk(mu_);
                live_.erase(t->id);
                switch (out)
                {
                    case Outcome::Completed:
                        ++counters_.completed;
                        break;
                    case Outcome::Cancelled:
                        ++counters_.cancelled;
                        break;
                    case Outcome::Superseded:
                        ++counters_.superseded;
                        break;
                    case Outcome::Failed:
                        ++counters_.failed;
                        break;
                    case Outcome::TimedOut:
                        ++counters_.timed_out;
                        break;
                }
            }
            if (t->spec.done)
            {
                try
                {
                    t->spec.done(out, detail);
                }
                catch (...)
                {}
            }
            idle_cv_.notify_all();
        }

        void finish_unlocked_later(
            std::shared_ptr<Task> const& t,
            Outcome                      o,
            std::string const&           d
        )
        {
            if (t->spec.done)
            {
                try
                {
                    t->spec.done(o, d);
                }
                catch (...)
                {}
            }
        }

        void watchdog_loop()
        {
            std::unique_lock lk(wd_mu_);
            while (!stopping_flag())
            {
                wd_cv_.wait_for(lk, std::chrono::milliseconds(10));
                auto now = Clock::now();
                for (auto const& t : running_set_)
                {
                    auto budget = t->spec.budget;
                    if (budget.count() <= 0)
                    {
                        continue;
                    }
                    auto soft = budget;
                    auto hard =
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            budget * factor_
                        );
                    auto el =
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            now - t->started
                        );
                    if (el > soft)
                    {
                        t->token.request();  // cooperative stop first
                    }
                    if (el > hard && !t->hard_fired.exchange(true))
                    {
                        TaskId id    = t->id;
                        auto   label = t->spec.label;
                        lk.unlock();
                        if (on_hard_timeout_)
                        {
                            on_hard_timeout_(id, label);
                        }
                        lk.lock();
                        break;  // running_set_ may have changed
                    }
                }
            }
        }

        [[nodiscard]] bool stopping_flag() const
        {
            std::scoped_lock lk(mu_);
            return stopping_;
        }

        mutable std::mutex      mu_;
        std::condition_variable cv_, idle_cv_;
        std::array<std::deque<std::shared_ptr<Task>>, kPriorityCount> queues_;
        std::array<int, kPriorityCount>                   running_by_class_{};
        std::unordered_map<TaskId, std::shared_ptr<Task>> live_;
        Counters                                          counters_;
        TaskId                                            next_id_  = 0;
        bool                                              stopping_ = false;

        std::mutex                         wd_mu_;
        std::condition_variable            wd_cv_;
        std::vector<std::shared_ptr<Task>> running_set_;

        std::function<void(TaskId, std::string const&)> on_hard_timeout_;
        double                                          factor_;
        std::vector<std::thread>                        workers_;
        std::thread                                     watchdog_;
    };

}  // namespace cppls::sched
