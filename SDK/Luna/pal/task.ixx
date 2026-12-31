/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.thread;

export namespace luna::pal
{
    // The C thread trampoline is the only untyped boundary. Joining before
    // destruction keeps its argument alive for the duration of the call.
    template <class source, class consumer>
    class drain_task
    {
        thread_handle worker_;
        source& source_;
        consumer& consumer_;
        bool complete_;

        static auto run(void* context) noexcept -> void
        {
            auto& task = *static_cast<drain_task*>(context);
            task.complete_ = task.source_.flush(task.consumer_);
        }

    public:
        drain_task(source& input, consumer& sink) noexcept
            : source_(input), consumer_(sink), complete_(false) {}
        drain_task(const drain_task&) = delete;
        auto operator=(const drain_task&) -> drain_task& = delete;

        ~drain_task()
        {
            if (worker_.valid()) join();
            if (worker_.valid()) __builtin_trap();
        }

        [[nodiscard]] auto start() noexcept -> bool
        {
            if (worker_.valid() || !source_.size()) return false;
            complete_ = false;
            worker_ = thread_spawn(&run, this);
            return worker_.valid();
        }

        auto join() noexcept -> bool
        {
            if (!worker_.valid()) return false;
            if (thread_join(worker_) != pal_status::ok) return false;
            return complete_;
        }
    };
}
