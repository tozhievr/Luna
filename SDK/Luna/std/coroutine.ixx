/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.scalar;

export namespace std
{
    template <typename promise_t = void>
    class coroutine_handle;

    template <>
    class coroutine_handle<void>
    {
      public:

        constexpr coroutine_handle() noexcept = default;

        constexpr coroutine_handle(nullptr_t) noexcept
            : addr_(nullptr)
        {
        }

        auto operator=(nullptr_t) noexcept -> coroutine_handle&
        {
            addr_ = nullptr;
            return *this;
        }

        [[nodiscard]] constexpr auto address() const noexcept -> void*
        {
            return addr_;
        }

        [[nodiscard]] static constexpr auto from_address(void* addr) noexcept -> coroutine_handle
        {
            coroutine_handle h;
            h.addr_ = addr;
            return h;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return addr_ != nullptr;
        }

        [[nodiscard]] auto done() const noexcept -> bool
        {
            return __builtin_coro_done(addr_);
        }

        void operator()() const
        {
            resume();
        }

        void resume() const
        {
            __builtin_coro_resume(addr_);
        }

        void destroy() const noexcept
        {
            __builtin_coro_destroy(addr_);
        }

        [[nodiscard]] friend constexpr auto operator==(
            coroutine_handle x,
            coroutine_handle y
        ) noexcept -> bool = default;

        [[nodiscard]] friend constexpr auto operator<=>(
            coroutine_handle x,
            coroutine_handle y
        ) noexcept = default;

      private:

        void* addr_ = nullptr;
    };

    static_assert(
        sizeof(coroutine_handle<>) == 8 && alignof(coroutine_handle<>) == 8,
        "NPABI std::coroutine_handle<> must be 8 bytes, 8-byte aligned"
    );

}
