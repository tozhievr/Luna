/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;
import pal.native;
import pal.winnt.core;

export namespace luna::pal
{
    [[nodiscard]] inline auto thread_spawn(
        thread_entry_fn fn,
        void* arg,
        usize stack_bytes = 0u
    ) noexcept -> thread_handle
    {
        if constexpr (__luna_platform_type() == 2) return native::thread_spawn(fn, arg, stack_bytes);
        else return winnt::thread_spawn(fn, arg, stack_bytes);
    }

    [[nodiscard]] inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        if constexpr (__luna_platform_type() == 2) return native::thread_join(th);
        else return winnt::thread_join(th);
    }

    [[nodiscard]] inline auto thread_detach(thread_handle& th) noexcept -> pal_status
    {
        return winnt::thread_detach(th);
    }

    [[nodiscard]] inline auto hardware_concurrency() noexcept -> u32
    {
        return winnt::hardware_concurrency();
    }

    [[nodiscard]] inline auto tls_alloc(tls_slot& out) noexcept -> pal_status
    {
        return winnt::tls_alloc(out);
    }

    [[nodiscard]] inline auto tls_free(tls_slot slot) noexcept -> pal_status
    {
        return winnt::tls_free(slot);
    }

    [[nodiscard]] inline auto tls_get(tls_slot slot) noexcept -> void*
    {
        return winnt::tls_get(slot);
    }

    [[nodiscard]] inline auto tls_set(
        tls_slot slot,
        void* value
    ) noexcept -> pal_status
    {
        return winnt::tls_set(slot, value);
    }

    class io_queue
    {
      public:

        io_queue() noexcept = default;
        io_queue(io_queue const&) = delete;
        io_queue& operator=(io_queue const&) = delete;

        io_queue(io_queue&& other) noexcept
            : port_(other.port_)
        {
            other.port_ = nullptr;
        }

        io_queue& operator=(io_queue&& other) noexcept
        {
            if (this != &other)
            {
                destroy();
                port_ = other.port_;
                other.port_ = nullptr;
            }
            return *this;
        }

        ~io_queue() noexcept
        {
            destroy();
        }

        [[nodiscard]] pal_status create(u32 concurrency = 0u) noexcept
        {
            if (port_)
            {
                return pal_status::ok;
            }
            return winnt::iocp_create(port_, concurrency);
        }

        void destroy() noexcept
        {
            winnt::iocp_destroy(port_);
        }

        [[nodiscard]] bool valid() const noexcept
        {
            return port_ != nullptr;
        }

        [[nodiscard]] pal_status submit(io_op* op) noexcept
        {
            return winnt::iocp_submit(port_, op);
        }

        [[nodiscard]] pal_status poll_one(
            io_op*& out_op,
            u64 timeout_ns = 0ull
        ) noexcept
        {
            return winnt::iocp_poll(port_, out_op, timeout_ns);
        }

        u64 drain(u64 max_items = 0ull) noexcept
        {
            u64 count = 0ull;
            while (max_items == 0ull || count < max_items)
            {
                io_op* op = nullptr;
                pal_status st = poll_one(op, 0ull);
                if (st != pal_status::ok)
                {
                    break;
                }
                ++count;
            }
            return count;
        }

        [[nodiscard]] void* native_handle() const noexcept
        {
            return port_;
        }

      private:

        void* port_ = nullptr;
    };
}
