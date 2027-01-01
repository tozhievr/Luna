/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;
import pal.winnt.core;

namespace luna::pal::detail
{
    inline uptr active_terminate_handler = 0ull;
}

export namespace luna::pal
{
    inline auto set_terminate_handler(terminate_fn fn) noexcept -> terminate_fn
    {
        uptr prev = __atomic_exchange_n(
            &detail::active_terminate_handler,
            reinterpret_cast<uptr>(fn),
            __ATOMIC_ACQ_REL
        );
        return reinterpret_cast<terminate_fn>(prev);
    }

    [[nodiscard]] inline auto get_terminate_handler() noexcept -> terminate_fn
    {
        uptr cur = __atomic_load_n(
            &detail::active_terminate_handler,
            __ATOMIC_ACQUIRE
        );
        return reinterpret_cast<terminate_fn>(cur);
    }

    inline void terminate_now() noexcept
    {
        terminate_fn fn = get_terminate_handler();
        if (fn)
        {
            fn();
        }
        if constexpr (__luna_platform_type() == 1) winnt::process_abort();
        else __builtin_trap();
    }

    [[nodiscard]] inline auto capture_stacktrace(
        void** frames,
        u32 max_frames,
        u32 skip = 0u
    ) noexcept -> u32
    {
        return winnt::capture_stacktrace(frames, max_frames, skip);
    }

    class native_library
    {
      public:

        native_library() noexcept = default;
        native_library(native_library const&) = delete;
        native_library& operator=(native_library const&) = delete;

        native_library(native_library&& other) noexcept
            : handle_(other.handle_)
        {
            other.handle_ = nullptr;
        }

        native_library& operator=(native_library&& other) noexcept
        {
            if (this != &other)
            {
                unload();
                handle_ = other.handle_;
                other.handle_ = nullptr;
            }
            return *this;
        }

        ~native_library() noexcept
        {
            unload();
        }

        [[nodiscard]] pal_status load(char const* path) noexcept
        {
            unload();
            return winnt::native_load(path, handle_);
        }

        [[nodiscard]] void* symbol(char const* name) const noexcept
        {
            return winnt::native_symbol(handle_, name);
        }

        template <typename fn_t>
        [[nodiscard]] fn_t symbol_as(char const* name) const noexcept
        {
            return reinterpret_cast<fn_t>(symbol(name));
        }

        void unload() noexcept
        {
            winnt::native_unload(handle_);
        }

        [[nodiscard]] bool valid() const noexcept
        {
            return handle_ != nullptr;
        }

        [[nodiscard]] void* native_handle() const noexcept
        {
            return handle_;
        }

      private:

        void* handle_ = nullptr;
    };
}
