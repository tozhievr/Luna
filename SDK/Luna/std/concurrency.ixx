/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal;
import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.chrono;

namespace luna::conc_detail
{
    [[nodiscard]] constexpr auto load_order(int o) noexcept -> int
    {
        if (o == __ATOMIC_RELEASE || o == __ATOMIC_ACQ_REL)
        {
            return __ATOMIC_ACQUIRE;
        }
        return o;
    }

    [[nodiscard]] constexpr auto fail_order(int o) noexcept -> int
    {
        if (o == __ATOMIC_RELEASE)
        {
            return __ATOMIC_RELAXED;
        }
        if (o == __ATOMIC_ACQ_REL)
        {
            return __ATOMIC_ACQUIRE;
        }
        return o;
    }

    inline constexpr luna::pal::usize wait_bucket_count = 64u;

    struct wait_bucket
    {
        alignas(64) unsigned int seq = 0u;
    };

    inline wait_bucket g_wait_buckets[wait_bucket_count];

    [[nodiscard]] inline auto bucket_for(void const* addr) noexcept -> unsigned int*
    {
        luna::pal::uptr v = reinterpret_cast<luna::pal::uptr>(addr);
        luna::pal::usize idx = static_cast<luna::pal::usize>((v >> 3) ^ (v >> 11)) & (wait_bucket_count - 1u);
        return &g_wait_buckets[idx].seq;
    }

    template <typename dur_t>
    [[nodiscard]] inline auto to_rel_ns(dur_t const& d) noexcept -> luna::pal::u64
    {
        auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();
        if (ns <= 0)
        {
            return 0ull;
        }
        return static_cast<luna::pal::u64>(ns);
    }

    template <typename clock_t, typename dur_t>
    [[nodiscard]] inline auto to_rel_ns_until(
        std::chrono::time_point<clock_t, dur_t> const& tp
    ) noexcept -> luna::pal::u64
    {
        auto now = clock_t::now();
        if (tp <= now)
        {
            return 0ull;
        }
        return to_rel_ns(tp - now);
    }

    inline void futex_lock_word(unsigned int* word) noexcept
    {
        unsigned int expected = 0u;
        if (__atomic_compare_exchange_n(word, &expected, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        {
            return;
        }
        for (;;)
        {
            if (expected == 2u
                || __atomic_compare_exchange_n(word, &expected, 2u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            {
                if (expected == 0u)
                {
                    return;
                }
                (void)luna::pal::futex_wait(word, 2u, luna::pal::config::infinite_timeout);
            }
            expected = 0u;
            if (__atomic_compare_exchange_n(word, &expected, 2u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            {
                return;
            }
        }
    }

    [[nodiscard]] inline auto futex_try_lock_word(unsigned int* word) noexcept -> bool
    {
        unsigned int expected = 0u;
        return __atomic_compare_exchange_n(word, &expected, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    inline void futex_unlock_word(unsigned int* word) noexcept
    {
        if (__atomic_exchange_n(word, 0u, __ATOMIC_RELEASE) == 2u)
        {
            luna::pal::futex_wake_one(word);
        }
    }
}

export namespace luna::conc_detail
{
    // Zero-initialized storage shared by separately compiled SDK modules.
    struct static_mutex
    {
        unsigned int state;

        void lock() noexcept
        {
            futex_lock_word(&state);
        }

        void unlock() noexcept
        {
            futex_unlock_word(&state);
        }
    };
}

export namespace std
{
    // === <atomic> ===

    enum class memory_order : int
    {
        relaxed = __ATOMIC_RELAXED,
        consume = __ATOMIC_CONSUME,
        acquire = __ATOMIC_ACQUIRE,
        release = __ATOMIC_RELEASE,
        acq_rel = __ATOMIC_ACQ_REL,
        seq_cst = __ATOMIC_SEQ_CST
    };

    inline constexpr memory_order memory_order_relaxed = memory_order::relaxed;
    inline constexpr memory_order memory_order_consume = memory_order::consume;
    inline constexpr memory_order memory_order_acquire = memory_order::acquire;
    inline constexpr memory_order memory_order_release = memory_order::release;
    inline constexpr memory_order memory_order_acq_rel = memory_order::acq_rel;
    inline constexpr memory_order memory_order_seq_cst = memory_order::seq_cst;

    inline void atomic_thread_fence(memory_order order) noexcept
    {
        __atomic_thread_fence(static_cast<int>(order));
    }

    inline void atomic_signal_fence(memory_order order) noexcept
    {
        __atomic_signal_fence(static_cast<int>(order));
    }

    template <typename t>
    class atomic
    {
        static_assert(is_trivially_copyable_v<t>, "std::atomic<T> requires trivially copyable T");

      public:

        using value_type = t;

        static constexpr bool is_always_lock_free = __atomic_always_lock_free(sizeof(t), nullptr);

        constexpr atomic() noexcept = default;

        constexpr atomic(t desired) noexcept
            : value_(desired)
        {
        }

        atomic(atomic const&) = delete;
        auto operator=(atomic const&) -> atomic& = delete;

        [[nodiscard]] auto is_lock_free() const noexcept -> bool
        {
            return __atomic_is_lock_free(sizeof(t), &value_);
        }

        void store(t desired, memory_order order = memory_order_seq_cst) noexcept
        {
            __atomic_store(&value_, &desired, static_cast<int>(order));
        }

        [[nodiscard]] auto load(memory_order order = memory_order_seq_cst) const noexcept -> t
        {
            t result = t();
            __atomic_load(&value_, &result, luna::conc_detail::load_order(static_cast<int>(order)));
            return result;
        }

        auto operator=(t desired) noexcept -> t
        {
            store(desired);
            return desired;
        }

        [[nodiscard]] operator t() const noexcept
        {
            return load();
        }

        auto exchange(t desired, memory_order order = memory_order_seq_cst) noexcept -> t
        {
            t result = t();
            __atomic_exchange(&value_, &desired, &result, static_cast<int>(order));
            return result;
        }

        auto compare_exchange_weak(
            t& expected,
            t desired,
            memory_order success,
            memory_order failure
        ) noexcept -> bool
        {
            return __atomic_compare_exchange(
                &value_,
                &expected,
                &desired,
                true,
                static_cast<int>(success),
                luna::conc_detail::fail_order(static_cast<int>(failure))
            );
        }

        auto compare_exchange_weak(
            t& expected,
            t desired,
            memory_order order = memory_order_seq_cst
        ) noexcept -> bool
        {
            return compare_exchange_weak(expected, desired, order, order);
        }

        auto compare_exchange_strong(
            t& expected,
            t desired,
            memory_order success,
            memory_order failure
        ) noexcept -> bool
        {
            return __atomic_compare_exchange(
                &value_,
                &expected,
                &desired,
                false,
                static_cast<int>(success),
                luna::conc_detail::fail_order(static_cast<int>(failure))
            );
        }

        auto compare_exchange_strong(
            t& expected,
            t desired,
            memory_order order = memory_order_seq_cst
        ) noexcept -> bool
        {
            return compare_exchange_strong(expected, desired, order, order);
        }

        void wait(t old, memory_order order = memory_order_seq_cst) const noexcept
        {
            for (;;)
            {
                t cur = load(order);
                if (luna::pal::compare_bytes(&cur, &old, sizeof(t)) != 0)
                {
                    return;
                }
                if constexpr (sizeof(t) == 4 && alignof(t) >= 4)
                {
                    unsigned int exp = 0u;
                    luna::pal::copy_bytes(&exp, &old, 4u);
                    (void)luna::pal::futex_wait(
                        reinterpret_cast<unsigned int*>(const_cast<t*>(&value_)),
                        exp,
                        luna::pal::config::infinite_timeout
                    );
                }
                else
                {
                    unsigned int* b = luna::conc_detail::bucket_for(&value_);
                    unsigned int seq = __atomic_load_n(b, __ATOMIC_ACQUIRE);
                    t cur2 = load(order);
                    if (luna::pal::compare_bytes(&cur2, &old, sizeof(t)) != 0)
                    {
                        return;
                    }
                    (void)luna::pal::futex_wait(b, seq, luna::pal::config::infinite_timeout);
                }
            }
        }

        void notify_one() noexcept
        {
            if constexpr (sizeof(t) == 4 && alignof(t) >= 4)
            {
                luna::pal::futex_wake_one(reinterpret_cast<unsigned int*>(&value_));
            }
            else
            {
                unsigned int* b = luna::conc_detail::bucket_for(&value_);
                __atomic_add_fetch(b, 1u, __ATOMIC_RELEASE);
                luna::pal::futex_wake_one(b);
            }
        }

        void notify_all() noexcept
        {
            if constexpr (sizeof(t) == 4 && alignof(t) >= 4)
            {
                luna::pal::futex_wake_all(reinterpret_cast<unsigned int*>(&value_));
            }
            else
            {
                unsigned int* b = luna::conc_detail::bucket_for(&value_);
                __atomic_add_fetch(b, 1u, __ATOMIC_RELEASE);
                luna::pal::futex_wake_all(b);
            }
        }

        auto fetch_add(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_add(&value_, arg, static_cast<int>(order));
        }

        auto fetch_sub(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_sub(&value_, arg, static_cast<int>(order));
        }

        auto fetch_and(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_and(&value_, arg, static_cast<int>(order));
        }

        auto fetch_or(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_or(&value_, arg, static_cast<int>(order));
        }

        auto fetch_xor(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_xor(&value_, arg, static_cast<int>(order));
        }

        auto fetch_min(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, (arg < old ? arg : old), order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_max(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, (old < arg ? arg : old), order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_add(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires is_floating_point_v<t>
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, old + arg, order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_sub(t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires is_floating_point_v<t>
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, old - arg, order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_add(ptrdiff_t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires is_pointer_v<t>
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, old + arg, order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_sub(ptrdiff_t arg, memory_order order = memory_order_seq_cst) noexcept -> t
            requires is_pointer_v<t>
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, old - arg, order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto operator++() noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_pointer_v<t>)
        {
            return fetch_add(1) + 1;
        }

        auto operator++(int) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_pointer_v<t>)
        {
            return fetch_add(1);
        }

        auto operator--() noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_pointer_v<t>)
        {
            return fetch_sub(1) - 1;
        }

        auto operator--(int) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_pointer_v<t>)
        {
            return fetch_sub(1);
        }

        auto operator+=(t arg) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            return fetch_add(arg) + arg;
        }

        auto operator-=(t arg) noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            return fetch_sub(arg) - arg;
        }

        auto operator+=(ptrdiff_t arg) noexcept -> t
            requires is_pointer_v<t>
        {
            return fetch_add(arg) + arg;
        }

        auto operator-=(ptrdiff_t arg) noexcept -> t
            requires is_pointer_v<t>
        {
            return fetch_sub(arg) - arg;
        }

        auto operator&=(t arg) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return fetch_and(arg) & arg;
        }

        auto operator|=(t arg) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return fetch_or(arg) | arg;
        }

        auto operator^=(t arg) noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return fetch_xor(arg) ^ arg;
        }

      private:

        alignas(sizeof(t) >= alignof(t) ? sizeof(t) : alignof(t)) t value_ = t();
    };

    template <typename t>
    class atomic_ref
    {
        static_assert(is_trivially_copyable_v<t>, "std::atomic_ref<T> requires trivially copyable T");

      public:

        using value_type = t;
        static constexpr size_t required_alignment = sizeof(t) >= alignof(t) ? sizeof(t) : alignof(t);
        static constexpr bool is_always_lock_free = __atomic_always_lock_free(sizeof(t), nullptr);

        explicit atomic_ref(t& obj) noexcept
            : ptr_(&obj)
        {
        }

        atomic_ref(atomic_ref const&) noexcept = default;
        auto operator=(atomic_ref const&) -> atomic_ref& = delete;

        [[nodiscard]] auto address() const noexcept -> t*
        {
            return ptr_;
        }

        [[nodiscard]] auto is_lock_free() const noexcept -> bool
        {
            return __atomic_is_lock_free(sizeof(t), ptr_);
        }

        void store(t desired, memory_order order = memory_order_seq_cst) const noexcept
        {
            __atomic_store(ptr_, &desired, static_cast<int>(order));
        }

        [[nodiscard]] auto load(memory_order order = memory_order_seq_cst) const noexcept -> t
        {
            t result = t();
            __atomic_load(ptr_, &result, luna::conc_detail::load_order(static_cast<int>(order)));
            return result;
        }

        auto operator=(t desired) const noexcept -> t
        {
            store(desired);
            return desired;
        }

        [[nodiscard]] operator t() const noexcept
        {
            return load();
        }

        auto exchange(t desired, memory_order order = memory_order_seq_cst) const noexcept -> t
        {
            t result = t();
            __atomic_exchange(ptr_, &desired, &result, static_cast<int>(order));
            return result;
        }

        auto compare_exchange_weak(
            t& expected,
            t desired,
            memory_order success,
            memory_order failure
        ) const noexcept -> bool
        {
            return __atomic_compare_exchange(
                ptr_,
                &expected,
                &desired,
                true,
                static_cast<int>(success),
                luna::conc_detail::fail_order(static_cast<int>(failure))
            );
        }

        auto compare_exchange_weak(
            t& expected,
            t desired,
            memory_order order = memory_order_seq_cst
        ) const noexcept -> bool
        {
            return compare_exchange_weak(expected, desired, order, order);
        }

        auto compare_exchange_strong(
            t& expected,
            t desired,
            memory_order success,
            memory_order failure
        ) const noexcept -> bool
        {
            return __atomic_compare_exchange(
                ptr_,
                &expected,
                &desired,
                false,
                static_cast<int>(success),
                luna::conc_detail::fail_order(static_cast<int>(failure))
            );
        }

        auto compare_exchange_strong(
            t& expected,
            t desired,
            memory_order order = memory_order_seq_cst
        ) const noexcept -> bool
        {
            return compare_exchange_strong(expected, desired, order, order);
        }

        void wait(t old, memory_order order = memory_order_seq_cst) const noexcept
        {
            for (;;)
            {
                t cur = load(order);
                if (luna::pal::compare_bytes(&cur, &old, sizeof(t)) != 0)
                {
                    return;
                }
                unsigned int* b = luna::conc_detail::bucket_for(ptr_);
                unsigned int seq = __atomic_load_n(b, __ATOMIC_ACQUIRE);
                t cur2 = load(order);
                if (luna::pal::compare_bytes(&cur2, &old, sizeof(t)) != 0)
                {
                    return;
                }
                (void)luna::pal::futex_wait(b, seq, luna::pal::config::infinite_timeout);
            }
        }

        void notify_one() const noexcept
        {
            unsigned int* b = luna::conc_detail::bucket_for(ptr_);
            __atomic_add_fetch(b, 1u, __ATOMIC_RELEASE);
            luna::pal::futex_wake_one(b);
        }

        void notify_all() const noexcept
        {
            unsigned int* b = luna::conc_detail::bucket_for(ptr_);
            __atomic_add_fetch(b, 1u, __ATOMIC_RELEASE);
            luna::pal::futex_wake_all(b);
        }

        auto fetch_add(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_add(ptr_, arg, static_cast<int>(order));
        }

        auto fetch_sub(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_sub(ptr_, arg, static_cast<int>(order));
        }

        auto fetch_and(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_and(ptr_, arg, static_cast<int>(order));
        }

        auto fetch_or(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_or(ptr_, arg, static_cast<int>(order));
        }

        auto fetch_xor(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires (is_integral_v<t> && !is_same_v<t, bool>)
        {
            return __atomic_fetch_xor(ptr_, arg, static_cast<int>(order));
        }

        auto fetch_min(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, (arg < old ? arg : old), order, memory_order_relaxed))
            {
            }
            return old;
        }

        auto fetch_max(t arg, memory_order order = memory_order_seq_cst) const noexcept -> t
            requires ((is_integral_v<t> && !is_same_v<t, bool>) || is_floating_point_v<t>)
        {
            t old = load(memory_order_relaxed);
            while (!compare_exchange_weak(old, (old < arg ? arg : old), order, memory_order_relaxed))
            {
            }
            return old;
        }

      private:

        t* ptr_ = nullptr;
    };

    class atomic_flag
    {
      public:

        constexpr atomic_flag() noexcept = default;
        atomic_flag(atomic_flag const&) = delete;
        auto operator=(atomic_flag const&) -> atomic_flag& = delete;

        [[nodiscard]] auto test(memory_order order = memory_order_seq_cst) const noexcept -> bool
        {
            return __atomic_load_n(&flag_, luna::conc_detail::load_order(static_cast<int>(order))) != 0u;
        }

        auto test_and_set(memory_order order = memory_order_seq_cst) noexcept -> bool
        {
            return __atomic_exchange_n(&flag_, 1u, static_cast<int>(order)) != 0u;
        }

        void clear(memory_order order = memory_order_seq_cst) noexcept
        {
            __atomic_store_n(&flag_, 0u, static_cast<int>(order));
        }

        void wait(bool old, memory_order order = memory_order_seq_cst) const noexcept
        {
            unsigned int const target = old ? 1u : 0u;
            while (__atomic_load_n(&flag_, luna::conc_detail::load_order(static_cast<int>(order))) == target)
            {
                (void)luna::pal::futex_wait(
                    const_cast<unsigned int*>(&flag_),
                    target,
                    luna::pal::config::infinite_timeout
                );
            }
        }

        void notify_one() noexcept
        {
            luna::pal::futex_wake_one(&flag_);
        }

        void notify_all() noexcept
        {
            luna::pal::futex_wake_all(&flag_);
        }

      private:

        unsigned int flag_ = 0u;
    };

    using atomic_bool = atomic<bool>;
    using atomic_char = atomic<char>;
    using atomic_schar = atomic<signed char>;
    using atomic_uchar = atomic<unsigned char>;
    using atomic_short = atomic<short>;
    using atomic_ushort = atomic<unsigned short>;
    using atomic_int = atomic<int>;
    using atomic_uint = atomic<unsigned int>;
    using atomic_long = atomic<long>;
    using atomic_ulong = atomic<unsigned long>;
    using atomic_llong = atomic<long long>;
    using atomic_ullong = atomic<unsigned long long>;
    using atomic_int8_t = atomic<int8_t>;
    using atomic_uint8_t = atomic<uint8_t>;
    using atomic_int16_t = atomic<int16_t>;
    using atomic_uint16_t = atomic<uint16_t>;
    using atomic_int32_t = atomic<int32_t>;
    using atomic_uint32_t = atomic<uint32_t>;
    using atomic_int64_t = atomic<int64_t>;
    using atomic_uint64_t = atomic<uint64_t>;
    using atomic_size_t = atomic<size_t>;
    using atomic_ptrdiff_t = atomic<ptrdiff_t>;
    using atomic_intptr_t = atomic<intptr_t>;
    using atomic_uintptr_t = atomic<uintptr_t>;
    using atomic_signed_lock_free = atomic<int32_t>;
    using atomic_unsigned_lock_free = atomic<uint32_t>;

    template <typename t>
    inline void atomic_store(atomic<t>* a, t v) noexcept
    {
        a->store(v);
    }

    template <typename t>
    inline void atomic_store_explicit(atomic<t>* a, t v, memory_order o) noexcept
    {
        a->store(v, o);
    }

    template <typename t>
    [[nodiscard]] inline auto atomic_load(atomic<t> const* a) noexcept -> t
    {
        return a->load();
    }

    template <typename t>
    [[nodiscard]] inline auto atomic_load_explicit(atomic<t> const* a, memory_order o) noexcept -> t
    {
        return a->load(o);
    }

    template <typename t>
    inline auto atomic_exchange(atomic<t>* a, t v) noexcept -> t
    {
        return a->exchange(v);
    }

    template <typename t>
    inline auto atomic_exchange_explicit(atomic<t>* a, t v, memory_order o) noexcept -> t
    {
        return a->exchange(v, o);
    }

    template <typename t>
    inline auto atomic_compare_exchange_weak(atomic<t>* a, t* exp, t des) noexcept -> bool
    {
        return a->compare_exchange_weak(*exp, des);
    }

    template <typename t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline auto atomic_compare_exchange_weak_explicit(
        atomic<t>* a,
        t* exp,
        t des,
        memory_order succ,
        memory_order fail
    ) noexcept -> bool
    {
        return a->compare_exchange_weak(*exp, des, succ, fail);
    }

    template <typename t>
    inline auto atomic_compare_exchange_strong(atomic<t>* a, t* exp, t des) noexcept -> bool
    {
        return a->compare_exchange_strong(*exp, des);
    }

    template <typename t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline auto atomic_compare_exchange_strong_explicit(
        atomic<t>* a,
        t* exp,
        t des,
        memory_order succ,
        memory_order fail
    ) noexcept -> bool
    {
        return a->compare_exchange_strong(*exp, des, succ, fail);
    }

    template <typename t>
    inline void atomic_wait(atomic<t> const* a, t old) noexcept
    {
        a->wait(old);
    }

    template <typename t>
    inline void atomic_wait_explicit(atomic<t> const* a, t old, memory_order o) noexcept
    {
        a->wait(old, o);
    }

    template <typename t>
    inline void atomic_notify_one(atomic<t>* a) noexcept
    {
        a->notify_one();
    }

    template <typename t>
    inline void atomic_notify_all(atomic<t>* a) noexcept
    {
        a->notify_all();
    }

    // === <mutex> ===

    class mutex
    {
      public:

        using native_handle_type = unsigned int*;

        constexpr mutex() noexcept = default;
        ~mutex() noexcept = default;
        mutex(mutex const&) = delete;
        auto operator=(mutex const&) -> mutex& = delete;

        void lock() noexcept
        {
            luna::conc_detail::futex_lock_word(&state_);
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            return luna::conc_detail::futex_try_lock_word(&state_);
        }

        void unlock() noexcept
        {
            luna::conc_detail::futex_unlock_word(&state_);
        }

        [[nodiscard]] auto native_handle() noexcept -> native_handle_type
        {
            return &state_;
        }

      private:

        unsigned int state_ = 0u;
    };

    static_assert(sizeof(mutex) == 4 && alignof(mutex) == 4, "NPABI std::mutex must be 4-byte aligned 4-byte futex");

    class recursive_mutex
    {
      public:

        constexpr recursive_mutex() noexcept = default;
        ~recursive_mutex() noexcept = default;
        recursive_mutex(recursive_mutex const&) = delete;
        auto operator=(recursive_mutex const&) -> recursive_mutex& = delete;

        void lock() noexcept
        {
            luna::pal::u64 const tid = luna::pal::thread_id();
            if (__atomic_load_n(&owner_, __ATOMIC_RELAXED) == tid)
            {
                ++depth_;
                return;
            }
            luna::conc_detail::futex_lock_word(&lock_word_);
            __atomic_store_n(&owner_, tid, __ATOMIC_RELAXED);
            depth_ = 1u;
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            luna::pal::u64 const tid = luna::pal::thread_id();
            if (__atomic_load_n(&owner_, __ATOMIC_RELAXED) == tid)
            {
                ++depth_;
                return true;
            }
            if (luna::conc_detail::futex_try_lock_word(&lock_word_))
            {
                __atomic_store_n(&owner_, tid, __ATOMIC_RELAXED);
                depth_ = 1u;
                return true;
            }
            return false;
        }

        void unlock() noexcept
        {
            if (--depth_ == 0u)
            {
                __atomic_store_n(&owner_, 0ull, __ATOMIC_RELAXED);
                luna::conc_detail::futex_unlock_word(&lock_word_);
            }
        }

      private:

        unsigned int lock_word_ = 0u;
        unsigned int depth_ = 0u;
        luna::pal::u64 owner_ = 0ull;
    };

    class timed_mutex
    {
      public:

        constexpr timed_mutex() noexcept = default;
        ~timed_mutex() noexcept = default;
        timed_mutex(timed_mutex const&) = delete;
        auto operator=(timed_mutex const&) -> timed_mutex& = delete;

        void lock() noexcept
        {
            luna::conc_detail::futex_lock_word(&state_);
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            return luna::conc_detail::futex_try_lock_word(&state_);
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_lock_for(chrono::duration<rep_t, period_t> const& rel_time) noexcept -> bool
        {
            return try_lock_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_lock_until(chrono::time_point<clock_t, dur_t> const& abs_time) noexcept -> bool
        {
            if (try_lock())
            {
                return true;
            }
            for (;;)
            {
                luna::pal::u64 rem = luna::conc_detail::to_rel_ns_until(abs_time);
                if (rem == 0ull)
                {
                    return try_lock();
                }
                unsigned int expected = 1u;
                (void)__atomic_compare_exchange_n(&state_, &expected, 2u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
                if (expected == 0u)
                {
                    if (__atomic_compare_exchange_n(&state_, &expected, 2u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                    {
                        return true;
                    }
                }
                (void)luna::pal::futex_wait(&state_, 2u, rem);
                expected = 0u;
                if (__atomic_compare_exchange_n(&state_, &expected, 2u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                {
                    return true;
                }
            }
        }

        void unlock() noexcept
        {
            luna::conc_detail::futex_unlock_word(&state_);
        }

      private:

        unsigned int state_ = 0u;
    };

    class recursive_timed_mutex
    {
      public:

        constexpr recursive_timed_mutex() noexcept = default;
        ~recursive_timed_mutex() noexcept = default;
        recursive_timed_mutex(recursive_timed_mutex const&) = delete;
        auto operator=(recursive_timed_mutex const&) -> recursive_timed_mutex& = delete;

        void lock() noexcept
        {
            luna::pal::u64 const tid = luna::pal::thread_id();
            if (__atomic_load_n(&owner_, __ATOMIC_RELAXED) == tid)
            {
                ++depth_;
                return;
            }
            base_.lock();
            __atomic_store_n(&owner_, tid, __ATOMIC_RELAXED);
            depth_ = 1u;
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            luna::pal::u64 const tid = luna::pal::thread_id();
            if (__atomic_load_n(&owner_, __ATOMIC_RELAXED) == tid)
            {
                ++depth_;
                return true;
            }
            if (base_.try_lock())
            {
                __atomic_store_n(&owner_, tid, __ATOMIC_RELAXED);
                depth_ = 1u;
                return true;
            }
            return false;
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_lock_for(chrono::duration<rep_t, period_t> const& rel_time) noexcept -> bool
        {
            return try_lock_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_lock_until(chrono::time_point<clock_t, dur_t> const& abs_time) noexcept -> bool
        {
            luna::pal::u64 const tid = luna::pal::thread_id();
            if (__atomic_load_n(&owner_, __ATOMIC_RELAXED) == tid)
            {
                ++depth_;
                return true;
            }
            if (base_.try_lock_until(abs_time))
            {
                __atomic_store_n(&owner_, tid, __ATOMIC_RELAXED);
                depth_ = 1u;
                return true;
            }
            return false;
        }

        void unlock() noexcept
        {
            if (--depth_ == 0u)
            {
                __atomic_store_n(&owner_, 0ull, __ATOMIC_RELAXED);
                base_.unlock();
            }
        }

      private:

        timed_mutex base_ = timed_mutex();
        unsigned int depth_ = 0u;
        luna::pal::u64 owner_ = 0ull;
    };

    struct defer_lock_t
    {
        explicit defer_lock_t() = default;
    };

    struct try_to_lock_t
    {
        explicit try_to_lock_t() = default;
    };

    struct adopt_lock_t
    {
        explicit adopt_lock_t() = default;
    };

    inline constexpr defer_lock_t defer_lock = defer_lock_t();
    inline constexpr try_to_lock_t try_to_lock = try_to_lock_t();
    inline constexpr adopt_lock_t adopt_lock = adopt_lock_t();

    template <typename mutex_t>
    class lock_guard
    {
      public:

        using mutex_type = mutex_t;

        explicit lock_guard(mutex_t& m)
            : m_(m)
        {
            m_.lock();
        }

        lock_guard(mutex_t& m, adopt_lock_t) noexcept
            : m_(m)
        {
        }

        ~lock_guard()
        {
            m_.unlock();
        }

        lock_guard(lock_guard const&) = delete;
        auto operator=(lock_guard const&) -> lock_guard& = delete;

      private:

        mutex_t& m_;
    };

    template <typename mutex_t>
    class unique_lock
    {
      public:

        using mutex_type = mutex_t;

        unique_lock() noexcept = default;

        explicit unique_lock(mutex_t& m)
            : m_(&m)
            , owns_(true)
        {
            m_->lock();
        }

        unique_lock(mutex_t& m, defer_lock_t) noexcept
            : m_(&m)
            , owns_(false)
        {
        }

        unique_lock(mutex_t& m, try_to_lock_t)
            : m_(&m)
            , owns_(m_->try_lock())
        {
        }

        unique_lock(mutex_t& m, adopt_lock_t) noexcept
            : m_(&m)
            , owns_(true)
        {
        }

        template <typename clock_t, typename dur_t>
        unique_lock(mutex_t& m, chrono::time_point<clock_t, dur_t> const& abs_time)
            : m_(&m)
            , owns_(m_->try_lock_until(abs_time))
        {
        }

        template <typename rep_t, typename period_t>
        unique_lock(mutex_t& m, chrono::duration<rep_t, period_t> const& rel_time)
            : m_(&m)
            , owns_(m_->try_lock_for(rel_time))
        {
        }

        ~unique_lock()
        {
            if (owns_ && m_)
            {
                m_->unlock();
            }
        }

        unique_lock(unique_lock const&) = delete;
        auto operator=(unique_lock const&) -> unique_lock& = delete;

        unique_lock(unique_lock&& other) noexcept
            : m_(other.m_)
            , owns_(other.owns_)
        {
            other.m_ = nullptr;
            other.owns_ = false;
        }

        auto operator=(unique_lock&& other) noexcept -> unique_lock&
        {
            if (this != &other)
            {
                if (owns_ && m_)
                {
                    m_->unlock();
                }
                m_ = other.m_;
                owns_ = other.owns_;
                other.m_ = nullptr;
                other.owns_ = false;
            }
            return *this;
        }

        void lock()
        {
            if (!m_ || owns_)
            {
                throw runtime_error("unique_lock::lock: invalid state");
            }
            m_->lock();
            owns_ = true;
        }

        [[nodiscard]] auto try_lock() -> bool
        {
            if (!m_ || owns_)
            {
                throw runtime_error("unique_lock::try_lock: invalid state");
            }
            owns_ = m_->try_lock();
            return owns_;
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_lock_for(chrono::duration<rep_t, period_t> const& rel_time) -> bool
        {
            if (!m_ || owns_)
            {
                throw runtime_error("unique_lock::try_lock_for: invalid state");
            }
            owns_ = m_->try_lock_for(rel_time);
            return owns_;
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_lock_until(chrono::time_point<clock_t, dur_t> const& abs_time) -> bool
        {
            if (!m_ || owns_)
            {
                throw runtime_error("unique_lock::try_lock_until: invalid state");
            }
            owns_ = m_->try_lock_until(abs_time);
            return owns_;
        }

        void unlock()
        {
            if (!m_ || !owns_)
            {
                throw runtime_error("unique_lock::unlock: not locked");
            }
            m_->unlock();
            owns_ = false;
        }

        void swap(unique_lock& other) noexcept
        {
            std::swap(m_, other.m_);
            std::swap(owns_, other.owns_);
        }

        [[nodiscard]] auto release() noexcept -> mutex_t*
        {
            mutex_t* prev = m_;
            m_ = nullptr;
            owns_ = false;
            return prev;
        }

        [[nodiscard]] auto owns_lock() const noexcept -> bool
        {
            return owns_;
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return owns_;
        }

        [[nodiscard]] auto mutex() const noexcept -> mutex_t*
        {
            return m_;
        }

      private:

        mutex_t* m_ = nullptr;
        bool owns_ = false;
    };

    template <typename mutex_t>
    inline void swap(unique_lock<mutex_t>& a, unique_lock<mutex_t>& b) noexcept
    {
        a.swap(b);
    }

    template <typename l1_t, typename l2_t>
    [[nodiscard]] inline auto try_lock(l1_t& l1, l2_t& l2) -> int
    {
        unique_lock<l1_t> u1(l1, try_to_lock);
        if (!u1)
        {
            return 0;
        }
        if (!l2.try_lock())
        {
            return 1;
        }
        (void)u1.release();
        return -1;
    }

    template <typename l1_t, typename l2_t, typename l3_t, typename... ln_t>
    [[nodiscard]] inline auto try_lock(l1_t& l1, l2_t& l2, l3_t& l3, ln_t&... ln) -> int
    {
        unique_lock<l1_t> u1(l1, try_to_lock);
        if (!u1)
        {
            return 0;
        }
        int const r = try_lock(l2, l3, ln...);
        if (r != -1)
        {
            return r + 1;
        }
        (void)u1.release();
        return -1;
    }

    template <typename l1_t, typename l2_t>
    inline void lock(l1_t& l1, l2_t& l2)
    {
        for (;;)
        {
            {
                unique_lock<l1_t> u1(l1);
                if (l2.try_lock())
                {
                    (void)u1.release();
                    return;
                }
            }
            luna::pal::thread_yield();
            {
                unique_lock<l2_t> u2(l2);
                if (l1.try_lock())
                {
                    (void)u2.release();
                    return;
                }
            }
            luna::pal::thread_yield();
        }
    }

    template <typename l1_t, typename l2_t, typename l3_t, typename... ln_t>
    inline void lock(l1_t& l1, l2_t& l2, l3_t& l3, ln_t&... ln)
    {
        for (;;)
        {
            unique_lock<l1_t> u1(l1);
            if (try_lock(l2, l3, ln...) == -1)
            {
                (void)u1.release();
                return;
            }
            u1.unlock();
            luna::pal::thread_yield();
        }
    }

    template <typename... mutexes_t>
    class scoped_lock;

    template <>
    class scoped_lock<>
    {
      public:

        explicit scoped_lock() = default;
        explicit scoped_lock(adopt_lock_t) noexcept
        {
        }
        ~scoped_lock() = default;
        scoped_lock(scoped_lock const&) = delete;
        auto operator=(scoped_lock const&) -> scoped_lock& = delete;
    };

    template <typename mutex_t>
    class scoped_lock<mutex_t>
    {
      public:

        explicit scoped_lock(mutex_t& m)
            : m_(m)
        {
            m_.lock();
        }

        scoped_lock(adopt_lock_t, mutex_t& m) noexcept
            : m_(m)
        {
        }

        ~scoped_lock()
        {
            m_.unlock();
        }

        scoped_lock(scoped_lock const&) = delete;
        auto operator=(scoped_lock const&) -> scoped_lock& = delete;

      private:

        mutex_t& m_;
    };

    template <typename... mutexes_t>
    class scoped_lock
    {
      public:

        explicit scoped_lock(mutexes_t&... ms)
            : ms_(tie(ms...))
        {
            std::lock(ms...);
        }

        explicit scoped_lock(adopt_lock_t, mutexes_t&... ms) noexcept
            : ms_(tie(ms...))
        {
        }

        ~scoped_lock()
        {
            apply([](auto&... m) noexcept
            {
                (m.unlock(), ...);
            }, ms_);
        }

        scoped_lock(scoped_lock const&) = delete;
        auto operator=(scoped_lock const&) -> scoped_lock& = delete;

      private:

        tuple<mutexes_t&...> ms_;
    };

    class once_flag
    {
      public:

        constexpr once_flag() noexcept = default;
        once_flag(once_flag const&) = delete;
        auto operator=(once_flag const&) -> once_flag& = delete;

      private:

        template <typename fn_t, typename... args_t>
        friend void call_once(once_flag& flag, fn_t&& fn, args_t&&... args);

        unsigned int state_ = 0u;
    };

    template <typename fn_t, typename... args_t>
    inline void call_once(once_flag& flag, fn_t&& fn, args_t&&... args)
    {
        if (__atomic_load_n(&flag.state_, __ATOMIC_ACQUIRE) == 2u)
        {
            return;
        }
        struct rollback_guard
        {
            unsigned int* state = nullptr;
            bool committed = false;

            ~rollback_guard() noexcept
            {
                if (!committed && state)
                {
                    __atomic_store_n(state, 0u, __ATOMIC_RELEASE);
                    luna::pal::futex_wake_all(state);
                }
            }
        };
        for (;;)
        {
            unsigned int expected = 0u;
            if (__atomic_compare_exchange_n(&flag.state_, &expected, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            {
                rollback_guard guard;
                guard.state = &flag.state_;
                guard.committed = false;
                invoke(forward<fn_t>(fn), forward<args_t>(args)...);
                guard.committed = true;
                __atomic_store_n(&flag.state_, 2u, __ATOMIC_RELEASE);
                luna::pal::futex_wake_all(&flag.state_);
                return;
            }
            if (expected == 2u)
            {
                return;
            }
            (void)luna::pal::futex_wait(&flag.state_, 1u, luna::pal::config::infinite_timeout);
            if (__atomic_load_n(&flag.state_, __ATOMIC_ACQUIRE) == 2u)
            {
                return;
            }
        }
    }

    // === <shared_mutex> ===

    class shared_mutex
    {
      public:

        constexpr shared_mutex() noexcept = default;
        ~shared_mutex() noexcept = default;
        shared_mutex(shared_mutex const&) = delete;
        auto operator=(shared_mutex const&) -> shared_mutex& = delete;

        void lock() noexcept
        {
            luna::conc_detail::futex_lock_word(&writer_lock_);
            while (__atomic_load_n(&readers_, __ATOMIC_ACQUIRE) != 0u)
            {
                unsigned int r = __atomic_load_n(&readers_, __ATOMIC_ACQUIRE);
                if (r == 0u)
                {
                    break;
                }
                (void)luna::pal::futex_wait(&readers_, r, luna::pal::config::infinite_timeout);
            }
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            if (!luna::conc_detail::futex_try_lock_word(&writer_lock_))
            {
                return false;
            }
            if (__atomic_load_n(&readers_, __ATOMIC_ACQUIRE) == 0u)
            {
                return true;
            }
            luna::conc_detail::futex_unlock_word(&writer_lock_);
            return false;
        }

        void unlock() noexcept
        {
            luna::conc_detail::futex_unlock_word(&writer_lock_);
            luna::pal::futex_wake_all(&writer_lock_);
        }

        void lock_shared() noexcept
        {
            for (;;)
            {
                while (__atomic_load_n(&writer_lock_, __ATOMIC_ACQUIRE) != 0u)
                {
                    unsigned int w = __atomic_load_n(&writer_lock_, __ATOMIC_ACQUIRE);
                    if (w == 0u)
                    {
                        break;
                    }
                    (void)luna::pal::futex_wait(&writer_lock_, w, luna::pal::config::infinite_timeout);
                }
                __atomic_add_fetch(&readers_, 1u, __ATOMIC_ACQUIRE);
                if (__atomic_load_n(&writer_lock_, __ATOMIC_ACQUIRE) == 0u)
                {
                    return;
                }
                if (__atomic_sub_fetch(&readers_, 1u, __ATOMIC_RELEASE) == 0u)
                {
                    luna::pal::futex_wake_all(&readers_);
                }
            }
        }

        [[nodiscard]] auto try_lock_shared() noexcept -> bool
        {
            if (__atomic_load_n(&writer_lock_, __ATOMIC_ACQUIRE) != 0u)
            {
                return false;
            }
            __atomic_add_fetch(&readers_, 1u, __ATOMIC_ACQUIRE);
            if (__atomic_load_n(&writer_lock_, __ATOMIC_ACQUIRE) == 0u)
            {
                return true;
            }
            if (__atomic_sub_fetch(&readers_, 1u, __ATOMIC_RELEASE) == 0u)
            {
                luna::pal::futex_wake_all(&readers_);
            }
            return false;
        }

        void unlock_shared() noexcept
        {
            if (__atomic_sub_fetch(&readers_, 1u, __ATOMIC_RELEASE) == 0u)
            {
                luna::pal::futex_wake_all(&readers_);
            }
        }

      private:

        unsigned int writer_lock_ = 0u;
        unsigned int readers_ = 0u;
    };

    class shared_timed_mutex
    {
      public:

        constexpr shared_timed_mutex() noexcept = default;
        ~shared_timed_mutex() noexcept = default;
        shared_timed_mutex(shared_timed_mutex const&) = delete;
        auto operator=(shared_timed_mutex const&) -> shared_timed_mutex& = delete;

        void lock() noexcept
        {
            base_.lock();
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            return base_.try_lock();
        }

        void unlock() noexcept
        {
            base_.unlock();
        }

        void lock_shared() noexcept
        {
            base_.lock_shared();
        }

        [[nodiscard]] auto try_lock_shared() noexcept -> bool
        {
            return base_.try_lock_shared();
        }

        void unlock_shared() noexcept
        {
            base_.unlock_shared();
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_lock_for(chrono::duration<rep_t, period_t> const& rel_time) noexcept -> bool
        {
            return try_lock_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_lock_until(chrono::time_point<clock_t, dur_t> const& abs_time) noexcept -> bool
        {
            for (;;)
            {
                if (base_.try_lock())
                {
                    return true;
                }
                if (clock_t::now() >= abs_time)
                {
                    return false;
                }
                luna::pal::sleep_ns(100000ull);
            }
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_lock_shared_for(chrono::duration<rep_t, period_t> const& rel_time) noexcept -> bool
        {
            return try_lock_shared_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_lock_shared_until(chrono::time_point<clock_t, dur_t> const& abs_time) noexcept -> bool
        {
            for (;;)
            {
                if (base_.try_lock_shared())
                {
                    return true;
                }
                if (clock_t::now() >= abs_time)
                {
                    return false;
                }
                luna::pal::sleep_ns(100000ull);
            }
        }

      private:

        shared_mutex base_ = shared_mutex();
    };

    template <typename mutex_t>
    class shared_lock
    {
      public:

        using mutex_type = mutex_t;

        shared_lock() noexcept = default;

        explicit shared_lock(mutex_t& m)
            : m_(&m)
            , owns_(true)
        {
            m_->lock_shared();
        }

        shared_lock(mutex_t& m, defer_lock_t) noexcept
            : m_(&m)
            , owns_(false)
        {
        }

        shared_lock(mutex_t& m, try_to_lock_t)
            : m_(&m)
            , owns_(m_->try_lock_shared())
        {
        }

        shared_lock(mutex_t& m, adopt_lock_t) noexcept
            : m_(&m)
            , owns_(true)
        {
        }

        ~shared_lock()
        {
            if (owns_ && m_)
            {
                m_->unlock_shared();
            }
        }

        shared_lock(shared_lock const&) = delete;
        auto operator=(shared_lock const&) -> shared_lock& = delete;

        shared_lock(shared_lock&& other) noexcept
            : m_(other.m_)
            , owns_(other.owns_)
        {
            other.m_ = nullptr;
            other.owns_ = false;
        }

        auto operator=(shared_lock&& other) noexcept -> shared_lock&
        {
            if (this != &other)
            {
                if (owns_ && m_)
                {
                    m_->unlock_shared();
                }
                m_ = other.m_;
                owns_ = other.owns_;
                other.m_ = nullptr;
                other.owns_ = false;
            }
            return *this;
        }

        void lock()
        {
            if (!m_ || owns_)
            {
                throw runtime_error("shared_lock::lock: invalid state");
            }
            m_->lock_shared();
            owns_ = true;
        }

        [[nodiscard]] auto try_lock() -> bool
        {
            if (!m_ || owns_)
            {
                throw runtime_error("shared_lock::try_lock: invalid state");
            }
            owns_ = m_->try_lock_shared();
            return owns_;
        }

        void unlock()
        {
            if (!m_ || !owns_)
            {
                throw runtime_error("shared_lock::unlock: not locked");
            }
            m_->unlock_shared();
            owns_ = false;
        }

        [[nodiscard]] auto owns_lock() const noexcept -> bool
        {
            return owns_;
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return owns_;
        }

        [[nodiscard]] auto mutex() const noexcept -> mutex_t*
        {
            return m_;
        }

        [[nodiscard]] auto release() noexcept -> mutex_t*
        {
            mutex_t* prev = m_;
            m_ = nullptr;
            owns_ = false;
            return prev;
        }

      private:

        mutex_t* m_ = nullptr;
        bool owns_ = false;
    };

    // === <condition_variable> ===

    enum class cv_status
    {
        no_timeout = 0,
        timeout = 1
    };

    class condition_variable
    {
      public:

        constexpr condition_variable() noexcept = default;
        ~condition_variable() noexcept = default;
        condition_variable(condition_variable const&) = delete;
        auto operator=(condition_variable const&) -> condition_variable& = delete;

        void notify_one() noexcept
        {
            __atomic_add_fetch(&seq_, 1u, __ATOMIC_RELEASE);
            luna::pal::futex_wake_one(&seq_);
        }

        void notify_all() noexcept
        {
            __atomic_add_fetch(&seq_, 1u, __ATOMIC_RELEASE);
            luna::pal::futex_wake_all(&seq_);
        }

        void wait(unique_lock<mutex>& lk) noexcept
        {
            unsigned int const s = __atomic_load_n(&seq_, __ATOMIC_ACQUIRE);
            lk.unlock();
            (void)luna::pal::futex_wait(&seq_, s, luna::pal::config::infinite_timeout);
            lk.lock();
        }

        template <typename pred_t>
        void wait(unique_lock<mutex>& lk, pred_t pred)
        {
            while (!pred())
            {
                wait(lk);
            }
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto wait_until(
            unique_lock<mutex>& lk,
            chrono::time_point<clock_t, dur_t> const& abs_time
        ) -> cv_status
        {
            unsigned int const s = __atomic_load_n(&seq_, __ATOMIC_ACQUIRE);
            luna::pal::u64 const rem = luna::conc_detail::to_rel_ns_until(abs_time);
            if (rem == 0ull)
            {
                return cv_status::timeout;
            }
            lk.unlock();
            luna::pal::pal_status st = luna::pal::futex_wait(&seq_, s, rem);
            lk.lock();
            return st == luna::pal::pal_status::timed_out ? cv_status::timeout : cv_status::no_timeout;
        }

        template <typename clock_t, typename dur_t, typename pred_t>
        [[nodiscard]] auto wait_until(
            unique_lock<mutex>& lk,
            chrono::time_point<clock_t, dur_t> const& abs_time,
            pred_t pred
        ) -> bool
        {
            while (!pred())
            {
                if (wait_until(lk, abs_time) == cv_status::timeout)
                {
                    return pred();
                }
            }
            return true;
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto wait_for(
            unique_lock<mutex>& lk,
            chrono::duration<rep_t, period_t> const& rel_time
        ) -> cv_status
        {
            return wait_until(lk, chrono::steady_clock::now() + rel_time);
        }

        template <typename rep_t, typename period_t, typename pred_t>
        [[nodiscard]] auto wait_for(
            unique_lock<mutex>& lk,
            chrono::duration<rep_t, period_t> const& rel_time,
            pred_t pred
        ) -> bool
        {
            return wait_until(lk, chrono::steady_clock::now() + rel_time, move(pred));
        }

      private:

        unsigned int seq_ = 0u;
    };

    class condition_variable_any
    {
      public:

        condition_variable_any() = default;
        ~condition_variable_any() = default;
        condition_variable_any(condition_variable_any const&) = delete;
        auto operator=(condition_variable_any const&) -> condition_variable_any& = delete;

        void notify_one() noexcept
        {
            lock_guard<mutex> lg(internal_mtx_);
            cv_.notify_one();
        }

        void notify_all() noexcept
        {
            lock_guard<mutex> lg(internal_mtx_);
            cv_.notify_all();
        }

        template <typename lock_t>
        void wait(lock_t& lk)
        {
            unique_lock<mutex> inner(internal_mtx_);
            lk.unlock();
            cv_.wait(inner);
            inner.unlock();
            lk.lock();
        }

        template <typename lock_t, typename pred_t>
        void wait(lock_t& lk, pred_t pred)
        {
            while (!pred())
            {
                wait(lk);
            }
        }

        template <typename lock_t, typename clock_t, typename dur_t>
        [[nodiscard]] auto wait_until(
            lock_t& lk,
            chrono::time_point<clock_t, dur_t> const& abs_time
        ) -> cv_status
        {
            unique_lock<mutex> inner(internal_mtx_);
            lk.unlock();
            cv_status st = cv_.wait_until(inner, abs_time);
            inner.unlock();
            lk.lock();
            return st;
        }

        template <typename lock_t, typename clock_t, typename dur_t, typename pred_t>
        [[nodiscard]] auto wait_until(
            lock_t& lk,
            chrono::time_point<clock_t, dur_t> const& abs_time,
            pred_t pred
        ) -> bool
        {
            while (!pred())
            {
                if (wait_until(lk, abs_time) == cv_status::timeout)
                {
                    return pred();
                }
            }
            return true;
        }

        template <typename lock_t, typename rep_t, typename period_t>
        [[nodiscard]] auto wait_for(
            lock_t& lk,
            chrono::duration<rep_t, period_t> const& rel_time
        ) -> cv_status
        {
            return wait_until(lk, chrono::steady_clock::now() + rel_time);
        }

        template <typename lock_t, typename rep_t, typename period_t, typename pred_t>
        [[nodiscard]] auto wait_for(
            lock_t& lk,
            chrono::duration<rep_t, period_t> const& rel_time,
            pred_t pred
        ) -> bool
        {
            return wait_until(lk, chrono::steady_clock::now() + rel_time, move(pred));
        }

      private:

        mutex internal_mtx_ = mutex();
        condition_variable cv_ = condition_variable();
    };

    inline void notify_all_at_thread_exit(condition_variable& cond, unique_lock<mutex> lk)
    {
        if (lk.owns_lock())
        {
            lk.unlock();
        }
        cond.notify_all();
    }

    // === <semaphore> ===

    template <ptrdiff_t least_max_value = 0x7FFFFFFF>
    class counting_semaphore
    {
      public:

        static constexpr auto max() noexcept -> ptrdiff_t
        {
            return least_max_value;
        }

        constexpr explicit counting_semaphore(ptrdiff_t desired) noexcept
            : count_(desired)
        {
        }

        ~counting_semaphore() = default;
        counting_semaphore(counting_semaphore const&) = delete;
        auto operator=(counting_semaphore const&) -> counting_semaphore& = delete;

        void release(ptrdiff_t update = 1)
        {
            {
                lock_guard<mutex> lg(mtx_);
                count_ += update;
            }
            if (update > 1)
            {
                cv_.notify_all();
            }
            else if (update == 1)
            {
                cv_.notify_one();
            }
        }

        void acquire()
        {
            unique_lock<mutex> lk(mtx_);
            cv_.wait(lk, [this]() noexcept -> bool
            {
                return count_ > 0;
            });
            --count_;
        }

        [[nodiscard]] auto try_acquire() noexcept -> bool
        {
            lock_guard<mutex> lg(mtx_);
            if (count_ > 0)
            {
                --count_;
                return true;
            }
            return false;
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto try_acquire_for(chrono::duration<rep_t, period_t> const& rel_time) -> bool
        {
            return try_acquire_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto try_acquire_until(chrono::time_point<clock_t, dur_t> const& abs_time) -> bool
        {
            unique_lock<mutex> lk(mtx_);
            bool ok = cv_.wait_until(lk, abs_time, [this]() noexcept -> bool
            {
                return count_ > 0;
            });
            if (ok)
            {
                --count_;
                return true;
            }
            return false;
        }

      private:

        mutex mtx_ = mutex();
        condition_variable cv_ = condition_variable();
        ptrdiff_t count_ = 0;
    };

    using binary_semaphore = counting_semaphore<1>;

    // === <latch> ===

    class latch
    {
      public:

        static constexpr auto max() noexcept -> ptrdiff_t
        {
            return 0x7FFFFFFF;
        }

        constexpr explicit latch(ptrdiff_t expected) noexcept
            : count_(static_cast<unsigned int>(expected))
        {
        }

        ~latch() = default;
        latch(latch const&) = delete;
        auto operator=(latch const&) -> latch& = delete;

        void count_down(ptrdiff_t update = 1) noexcept
        {
            if (update <= 0)
            {
                return;
            }
            unsigned int rem = __atomic_sub_fetch(&count_, static_cast<unsigned int>(update), __ATOMIC_RELEASE);
            if (rem == 0u)
            {
                luna::pal::futex_wake_all(&count_);
            }
        }

        [[nodiscard]] auto try_wait() const noexcept -> bool
        {
            return __atomic_load_n(&count_, __ATOMIC_ACQUIRE) == 0u;
        }

        void wait() const noexcept
        {
            for (;;)
            {
                unsigned int c = __atomic_load_n(&count_, __ATOMIC_ACQUIRE);
                if (c == 0u)
                {
                    return;
                }
                (void)luna::pal::futex_wait(
                    const_cast<unsigned int*>(&count_),
                    c,
                    luna::pal::config::infinite_timeout
                );
            }
        }

        void arrive_and_wait(ptrdiff_t update = 1) noexcept
        {
            count_down(update);
            wait();
        }

      private:

        unsigned int count_ = 0u;
    };

    // === <barrier> ===

    namespace detail
    {
        struct empty_completion
        {
            constexpr void operator()() const noexcept
            {
            }
        };
    }

    template <typename completion_fn = detail::empty_completion>
    class barrier
    {
      public:

        class arrival_token
        {
          public:

            arrival_token(arrival_token&&) = default;
            auto operator=(arrival_token&&) -> arrival_token& = default;
            arrival_token(arrival_token const&) = delete;
            auto operator=(arrival_token const&) -> arrival_token& = delete;

          private:

            friend class barrier;

            explicit arrival_token(unsigned int p) noexcept
                : phase(p)
            {
            }

            unsigned int phase = 0u;
        };

        static constexpr auto max() noexcept -> ptrdiff_t
        {
            return 0x7FFFFFFF;
        }

        constexpr explicit barrier(
            ptrdiff_t expected,
            completion_fn f = completion_fn()
        )
            : initial_expected_(expected)
            , current_expected_(expected)
            , remaining_(expected)
            , completion_(move(f))
        {
        }

        ~barrier() = default;
        barrier(barrier const&) = delete;
        auto operator=(barrier const&) -> barrier& = delete;

        [[nodiscard]] auto arrive(ptrdiff_t update = 1) -> arrival_token
        {
            lock_guard<mutex> lg(mtx_);
            unsigned int const my_phase = phase_;
            remaining_ -= update;
            if (remaining_ == 0)
            {
                completion_();
                remaining_ = current_expected_;
                ++phase_;
                cv_.notify_all();
            }
            return arrival_token(my_phase);
        }

        void wait(arrival_token&& arrival) const
        {
            unique_lock<mutex> lk(mtx_);
            unsigned int const target_phase = arrival.phase;
            cv_.wait(lk, [this, target_phase]() noexcept -> bool
            {
                return phase_ != target_phase;
            });
        }

        void arrive_and_wait()
        {
            wait(arrive());
        }

        void arrive_and_drop()
        {
            lock_guard<mutex> lg(mtx_);
            --current_expected_;
            --remaining_;
            if (remaining_ == 0)
            {
                completion_();
                remaining_ = current_expected_;
                ++phase_;
                cv_.notify_all();
            }
        }

      private:

        mutable mutex mtx_ = mutex();
        mutable condition_variable cv_ = condition_variable();
        ptrdiff_t initial_expected_ = 0;
        ptrdiff_t current_expected_ = 0;
        ptrdiff_t remaining_ = 0;
        unsigned int phase_ = 0u;
        completion_fn completion_;
    };

    // === <stop_token> ===

    struct nostopstate_t
    {
        explicit nostopstate_t() = default;
    };

    inline constexpr nostopstate_t nostopstate = nostopstate_t();

    namespace detail
    {
        struct stop_cb_node
        {
            stop_cb_node* prev = nullptr;
            stop_cb_node* next = nullptr;
            void (*invoke_fn)(stop_cb_node*) noexcept = nullptr;
            bool* destroyed_flag = nullptr;
        };

        struct stop_shared_state
        {
            atomic<unsigned int> ref_count = atomic<unsigned int>(1u);
            atomic<unsigned int> source_count = atomic<unsigned int>(1u);
            atomic<unsigned int> stop_requested_flag = atomic<unsigned int>(0u);
            mutex list_mtx = mutex();
            stop_cb_node* head = nullptr;
            luna::pal::u64 notifying_tid = 0ull;
            atomic<unsigned int> active_cb_done = atomic<unsigned int>(0u);

            void add_ref() noexcept
            {
                ref_count.fetch_add(1u, memory_order_relaxed);
            }

            void release() noexcept
            {
                if (ref_count.fetch_sub(1u, memory_order_acq_rel) == 1u)
                {
                    this->~stop_shared_state();
                    luna::pal::heap_free(this, alignof(stop_shared_state));
                }
            }

            [[nodiscard]] auto request_stop() noexcept -> bool
            {
                if (stop_requested_flag.exchange(1u, memory_order_acq_rel) != 0u)
                {
                    return false;
                }
                luna::pal::u64 const tid = luna::pal::thread_id();
                unique_lock<mutex> lk(list_mtx);
                notifying_tid = tid;
                while (head != nullptr)
                {
                    stop_cb_node* node = head;
                    head = node->next;
                    if (head)
                    {
                        head->prev = nullptr;
                    }
                    node->prev = nullptr;
                    node->next = nullptr;
                    bool destroyed = false;
                    node->destroyed_flag = &destroyed;
                    active_cb_done.store(0u, memory_order_relaxed);
                    lk.unlock();

                    node->invoke_fn(node);

                    lk.lock();
                    if (!destroyed)
                    {
                        node->destroyed_flag = nullptr;
                    }
                    active_cb_done.store(1u, memory_order_release);
                    active_cb_done.notify_all();
                }
                notifying_tid = 0ull;
                return true;
            }

            auto register_cb(stop_cb_node* node) noexcept -> bool
            {
                unique_lock<mutex> lk(list_mtx);
                if (stop_requested_flag.load(memory_order_acquire) != 0u)
                {
                    return false;
                }
                node->prev = nullptr;
                node->next = head;
                if (head)
                {
                    head->prev = node;
                }
                head = node;
                return true;
            }

            void unregister_cb(stop_cb_node* node) noexcept
            {
                unique_lock<mutex> lk(list_mtx);
                if (node->destroyed_flag != nullptr)
                {
                    *node->destroyed_flag = true;
                    if (notifying_tid != luna::pal::thread_id())
                    {
                        lk.unlock();
                        active_cb_done.wait(0u, memory_order_acquire);
                    }
                    return;
                }
                if (node->prev)
                {
                    node->prev->next = node->next;
                }
                else if (head == node)
                {
                    head = node->next;
                }
                if (node->next)
                {
                    node->next->prev = node->prev;
                }
                node->prev = nullptr;
                node->next = nullptr;
            }
        };
    }

    class stop_source;

    template <typename callback_t>
    class stop_callback;

    class stop_token
    {
      public:

        stop_token() noexcept = default;

        stop_token(stop_token const& other) noexcept
            : state_(other.state_)
        {
            if (state_)
            {
                state_->add_ref();
            }
        }

        stop_token(stop_token&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        ~stop_token()
        {
            if (state_)
            {
                state_->release();
            }
        }

        auto operator=(stop_token const& other) noexcept -> stop_token&
        {
            if (this != &other)
            {
                if (other.state_)
                {
                    other.state_->add_ref();
                }
                if (state_)
                {
                    state_->release();
                }
                state_ = other.state_;
            }
            return *this;
        }

        auto operator=(stop_token&& other) noexcept -> stop_token&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        void swap(stop_token& other) noexcept
        {
            std::swap(state_, other.state_);
        }

        [[nodiscard]] auto stop_requested() const noexcept -> bool
        {
            return state_ != nullptr && state_->stop_requested_flag.load(memory_order_acquire) != 0u;
        }

        [[nodiscard]] auto stop_possible() const noexcept -> bool
        {
            if (!state_)
            {
                return false;
            }
            return state_->stop_requested_flag.load(memory_order_acquire) != 0u
                || state_->source_count.load(memory_order_acquire) != 0u;
        }

        [[nodiscard]] friend auto operator==(stop_token const& a, stop_token const& b) noexcept -> bool
        {
            return a.state_ == b.state_;
        }

      private:

        friend class stop_source;
        template <typename callback_t>
        friend class stop_callback;

        explicit stop_token(detail::stop_shared_state* st) noexcept
            : state_(st)
        {
            if (state_)
            {
                state_->add_ref();
            }
        }

        detail::stop_shared_state* state_ = nullptr;
    };

    class stop_source
    {
      public:

        stop_source()
        {
            void* mem = luna::pal::heap_alloc(sizeof(detail::stop_shared_state), alignof(detail::stop_shared_state));
            if (mem)
            {
                state_ = construct_at(static_cast<detail::stop_shared_state*>(mem));
            }
        }

        explicit stop_source(nostopstate_t) noexcept
            : state_(nullptr)
        {
        }

        stop_source(stop_source const& other) noexcept
            : state_(other.state_)
        {
            if (state_)
            {
                state_->add_ref();
                state_->source_count.fetch_add(1u, memory_order_relaxed);
            }
        }

        stop_source(stop_source&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        ~stop_source()
        {
            if (state_)
            {
                state_->source_count.fetch_sub(1u, memory_order_acq_rel);
                state_->release();
            }
        }

        auto operator=(stop_source const& other) noexcept -> stop_source&
        {
            if (this != &other)
            {
                stop_source tmp(other);
                swap(tmp);
            }
            return *this;
        }

        auto operator=(stop_source&& other) noexcept -> stop_source&
        {
            if (this != &other)
            {
                stop_source tmp(move(other));
                swap(tmp);
            }
            return *this;
        }

        void swap(stop_source& other) noexcept
        {
            std::swap(state_, other.state_);
        }

        [[nodiscard]] auto get_token() const noexcept -> stop_token
        {
            return stop_token(state_);
        }

        [[nodiscard]] auto stop_possible() const noexcept -> bool
        {
            return state_ != nullptr;
        }

        [[nodiscard]] auto stop_requested() const noexcept -> bool
        {
            return state_ != nullptr && state_->stop_requested_flag.load(memory_order_acquire) != 0u;
        }

        auto request_stop() noexcept -> bool
        {
            if (!state_)
            {
                return false;
            }
            return state_->request_stop();
        }

        [[nodiscard]] friend auto operator==(stop_source const& a, stop_source const& b) noexcept -> bool
        {
            return a.state_ == b.state_;
        }

      private:

        detail::stop_shared_state* state_ = nullptr;
    };

    template <typename callback_t>
    class stop_callback : private detail::stop_cb_node
    {
      public:

        using callback_type = callback_t;

        template <typename init_t>
        explicit stop_callback(stop_token const& st, init_t&& cb)
            : cb_(forward<init_t>(cb))
        {
            init(st.state_);
        }

        template <typename init_t>
        explicit stop_callback(stop_token&& st, init_t&& cb)
            : cb_(forward<init_t>(cb))
        {
            init(st.state_);
        }

        ~stop_callback()
        {
            if (registered_ && state_)
            {
                state_->unregister_cb(this);
                state_->release();
            }
        }

        stop_callback(stop_callback const&) = delete;
        auto operator=(stop_callback const&) -> stop_callback& = delete;

      private:

        static void run_cb(detail::stop_cb_node* n) noexcept
        {
            auto* self = static_cast<stop_callback*>(n);
            self->cb_();
        }

        void init(detail::stop_shared_state* st)
        {
            if (!st)
            {
                return;
            }
            if (st->stop_requested_flag.load(memory_order_acquire) != 0u)
            {
                cb_();
                return;
            }
            this->invoke_fn = &run_cb;
            st->add_ref();
            if (st->register_cb(this))
            {
                state_ = st;
                registered_ = true;
            }
            else
            {
                st->release();
                cb_();
            }
        }

        callback_t cb_;
        detail::stop_shared_state* state_ = nullptr;
        bool registered_ = false;
    };

    template <typename callback_t>
    stop_callback(stop_token, callback_t) -> stop_callback<callback_t>;

    // === <thread> ===

    class thread
    {
      public:

        class id
        {
          public:

            constexpr id() noexcept = default;

            constexpr explicit id(luna::pal::u64 v) noexcept
                : val_(v)
            {
            }

            [[nodiscard]] friend constexpr auto operator==(id x, id y) noexcept -> bool
            {
                return x.val_ == y.val_;
            }

            [[nodiscard]] friend constexpr auto operator<=>(id x, id y) noexcept = default;

          private:

            friend class thread;
            luna::pal::u64 val_ = 0ull;
        };

        using native_handle_type = luna::pal::thread_handle;

        thread() noexcept = default;

        template <typename fn_t, typename... args_t>
            requires (!is_same_v<remove_cvref_t<fn_t>, thread>)
        explicit thread(fn_t&& fn, args_t&&... args)
        {
            using tup_t = tuple<decay_t<fn_t>, decay_t<args_t>...>;
            struct runner
            {
                tup_t data;

                explicit runner(tup_t&& d)
                    : data(move(d))
                {
                }

                static void entry(void* p) noexcept
                {
                    auto* r = static_cast<runner*>(p);
                    apply([](auto& f, auto&... a)
                    {
                        invoke(move(f), move(a)...);
                    }, r->data);
                    r->~runner();
                    luna::pal::heap_free(r, alignof(runner));
                }
            };
            void* mem = luna::pal::heap_alloc(sizeof(runner), alignof(runner));
            if (!mem)
            {
                throw bad_alloc();
            }
            auto* r = construct_at(
                static_cast<runner*>(mem),
                tup_t(forward<fn_t>(fn), forward<args_t>(args)...)
            );
            handle_ = luna::pal::thread_spawn(&runner::entry, r);
            if (!handle_.valid())
            {
                r->~runner();
                luna::pal::heap_free(r, alignof(runner));
                throw runtime_error("std::thread: thread_spawn failed");
            }
        }

        thread(thread const&) = delete;
        auto operator=(thread const&) -> thread& = delete;

        thread(thread&& other) noexcept
            : handle_(other.handle_)
        {
            other.handle_ = luna::pal::thread_handle();
        }

        auto operator=(thread&& other) noexcept -> thread&
        {
            if (this != &other)
            {
                if (joinable())
                {
                    terminate();
                }
                handle_ = other.handle_;
                other.handle_ = luna::pal::thread_handle();
            }
            return *this;
        }

        ~thread()
        {
            if (joinable())
            {
                terminate();
            }
        }

        void swap(thread& other) noexcept
        {
            std::swap(handle_, other.handle_);
        }

        [[nodiscard]] auto joinable() const noexcept -> bool
        {
            return handle_.valid();
        }

        [[nodiscard]] auto get_id() const noexcept -> id
        {
            return id(handle_.id);
        }

        [[nodiscard]] auto native_handle() noexcept -> native_handle_type
        {
            return handle_;
        }

        void join()
        {
            if (!joinable())
            {
                throw runtime_error("std::thread::join: not joinable");
            }
            (void)luna::pal::thread_join(handle_);
            handle_ = luna::pal::thread_handle();
        }

        void detach()
        {
            if (!joinable())
            {
                throw runtime_error("std::thread::detach: not joinable");
            }
            (void)luna::pal::thread_detach(handle_);
            handle_ = luna::pal::thread_handle();
        }

        [[nodiscard]] static auto hardware_concurrency() noexcept -> unsigned int
        {
            return luna::pal::hardware_concurrency();
        }

      private:

        luna::pal::thread_handle handle_ = luna::pal::thread_handle();
    };

    inline void swap(thread& a, thread& b) noexcept
    {
        a.swap(b);
    }

    namespace this_thread
    {
        [[nodiscard]] inline auto get_id() noexcept -> thread::id
        {
            return thread::id(luna::pal::thread_id());
        }

        inline void yield() noexcept
        {
            luna::pal::thread_yield();
        }

        template <typename rep_t, typename period_t>
        inline void sleep_for(chrono::duration<rep_t, period_t> const& d)
        {
            auto ns = chrono::duration_cast<chrono::nanoseconds>(d).count();
            if (ns > 0)
            {
                luna::pal::sleep_ns(static_cast<luna::pal::u64>(ns));
            }
        }

        template <typename clock_t, typename dur_t>
        inline void sleep_until(chrono::time_point<clock_t, dur_t> const& tp)
        {
            auto now = clock_t::now();
            if (tp > now)
            {
                sleep_for(tp - now);
            }
        }
    }

    class jthread
    {
      public:

        using id = thread::id;
        using native_handle_type = thread::native_handle_type;

        jthread() noexcept
            : ssource_(nostopstate)
        {
        }

        template <typename fn_t, typename... args_t>
            requires (!is_same_v<remove_cvref_t<fn_t>, jthread>)
        explicit jthread(fn_t&& fn, args_t&&... args)
            : ssource_()
            , thread_(make_thread(forward<fn_t>(fn), forward<args_t>(args)...))
        {
        }

        jthread(jthread const&) = delete;
        auto operator=(jthread const&) -> jthread& = delete;
        jthread(jthread&&) noexcept = default;

        auto operator=(jthread&& other) noexcept -> jthread&
        {
            if (this != &other)
            {
                if (joinable())
                {
                    (void)request_stop();
                    join();
                }
                ssource_ = move(other.ssource_);
                thread_ = move(other.thread_);
            }
            return *this;
        }

        ~jthread()
        {
            if (joinable())
            {
                (void)request_stop();
                join();
            }
        }

        void swap(jthread& other) noexcept
        {
            ssource_.swap(other.ssource_);
            thread_.swap(other.thread_);
        }

        [[nodiscard]] auto joinable() const noexcept -> bool
        {
            return thread_.joinable();
        }

        void join()
        {
            thread_.join();
        }

        void detach()
        {
            thread_.detach();
        }

        [[nodiscard]] auto get_id() const noexcept -> id
        {
            return thread_.get_id();
        }

        [[nodiscard]] auto native_handle() noexcept -> native_handle_type
        {
            return thread_.native_handle();
        }

        [[nodiscard]] auto get_stop_source() noexcept -> stop_source
        {
            return ssource_;
        }

        [[nodiscard]] auto get_stop_token() const noexcept -> stop_token
        {
            return ssource_.get_token();
        }

        auto request_stop() noexcept -> bool
        {
            return ssource_.request_stop();
        }

        [[nodiscard]] static auto hardware_concurrency() noexcept -> unsigned int
        {
            return thread::hardware_concurrency();
        }

      private:

        template <typename fn_t, typename... args_t>
        auto make_thread(fn_t&& fn, args_t&&... args) -> thread
        {
            if constexpr (is_invocable_v<decay_t<fn_t>, stop_token, decay_t<args_t>...>)
            {
                return thread(forward<fn_t>(fn), ssource_.get_token(), forward<args_t>(args)...);
            }
            else
            {
                return thread(forward<fn_t>(fn), forward<args_t>(args)...);
            }
        }

        stop_source ssource_;
        thread thread_ = thread();
    };

    inline void swap(jthread& a, jthread& b) noexcept
    {
        a.swap(b);
    }

    // === <future> ===

    enum class future_errc
    {
        broken_promise = 1,
        future_already_retrieved = 2,
        promise_already_satisfied = 3,
        no_state = 4
    };

    enum class launch : unsigned int
    {
        async = 1u,
        deferred = 2u
    };

    [[nodiscard]] constexpr auto operator&(launch a, launch b) noexcept -> launch
    {
        return static_cast<launch>(static_cast<unsigned int>(a) & static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator|(launch a, launch b) noexcept -> launch
    {
        return static_cast<launch>(static_cast<unsigned int>(a) | static_cast<unsigned int>(b));
    }

    enum class future_status
    {
        ready = 0,
        timeout = 1,
        deferred = 2
    };

    class future_error_category final : public error_category
    {
      public:

        [[nodiscard]] auto name() const noexcept -> char const* override
        {
            return "future";
        }

        [[nodiscard]] auto message(int ev) const -> error_message override
        {
            switch (static_cast<future_errc>(ev))
            {
                case future_errc::broken_promise:
                    return error_message("broken promise");
                case future_errc::future_already_retrieved:
                    return error_message("future already retrieved");
                case future_errc::promise_already_satisfied:
                    return error_message("promise already satisfied");
                case future_errc::no_state:
                    return error_message("no associated state");
                default:
                    return error_message("unknown future error");
            }
        }
    };

    [[nodiscard]] inline auto future_category() noexcept -> error_category const&
    {
        static future_error_category const cat;
        return cat;
    }

    [[nodiscard]] inline auto make_error_code(future_errc e) noexcept -> error_code
    {
        return error_code(static_cast<int>(e), future_category());
    }

    class future_error : public logic_error
    {
      public:

        explicit future_error(future_errc ec)
            : logic_error(future_category().message(static_cast<int>(ec)).c_str())
            , ec_(make_error_code(ec))
        {
        }

        [[nodiscard]] auto code() const noexcept -> error_code const&
        {
            return ec_;
        }

      private:

        error_code ec_;
    };

    namespace detail
    {
        struct future_state_base
        {
            atomic<unsigned int> refs = atomic<unsigned int>(1u);
            mutex mtx = mutex();
            condition_variable cv = condition_variable();
            bool ready = false;
            bool retrieved = false;
            bool deferred = false;
            void (*run_deferred)(future_state_base*) = nullptr;
            void (*destroy_self)(future_state_base*) noexcept = nullptr;
            exception_ptr exc;

            virtual ~future_state_base() = default;

            void add_ref() noexcept
            {
                refs.fetch_add(1u, memory_order_relaxed);
            }

            void release() noexcept
            {
                if (refs.fetch_sub(1u, memory_order_acq_rel) == 1u)
                {
                    if (destroy_self)
                    {
                        destroy_self(this);
                    }
                }
            }

            void mark_broken() noexcept
            {
                lock_guard<mutex> lg(mtx);
                if (!ready)
                {
                    exc = make_exception_ptr(future_error(future_errc::broken_promise));
                    ready = true;
                    cv.notify_all();
                }
            }

            void set_exception_impl(exception_ptr p)
            {
                lock_guard<mutex> lg(mtx);
                if (ready)
                {
                    throw future_error(future_errc::promise_already_satisfied);
                }
                exc = move(p);
                ready = true;
                cv.notify_all();
            }

            void wait()
            {
                if (deferred && run_deferred)
                {
                    bool run_now = false;
                    {
                        lock_guard<mutex> lg(mtx);
                        if (!ready && deferred && run_deferred)
                        {
                            deferred = false;
                            run_now = true;
                        }
                    }
                    if (run_now)
                    {
                        run_deferred(this);
                    }
                }
                unique_lock<mutex> lk(mtx);
                cv.wait(lk, [this]() noexcept -> bool
                {
                    return ready;
                });
            }

            template <typename clock_t, typename dur_t>
            [[nodiscard]] auto wait_until(chrono::time_point<clock_t, dur_t> const& abs_time) -> future_status
            {
                unique_lock<mutex> lk(mtx);
                if (deferred)
                {
                    return future_status::deferred;
                }
                bool ok = cv.wait_until(lk, abs_time, [this]() noexcept -> bool
                {
                    return ready;
                });
                return ok ? future_status::ready : future_status::timeout;
            }
        };

        template <typename r_t>
        struct future_state : future_state_base
        {
            alignas(r_t) unsigned char storage[sizeof(r_t)];
            bool has_value = false;

            future_state() noexcept
            {
                for (size_t i = 0; i < sizeof(r_t); ++i)
                {
                    storage[i] = 0u;
                }
                destroy_self = &destroy_impl;
            }

            ~future_state() override
            {
                if (has_value)
                {
                    destroy_at(ptr());
                }
            }

            [[nodiscard]] auto ptr() noexcept -> r_t*
            {
                return launder(reinterpret_cast<r_t*>(storage));
            }

            static void destroy_impl(future_state_base* b) noexcept
            {
                auto* self = static_cast<future_state*>(b);
                self->~future_state();
                luna::pal::heap_free(self, alignof(future_state));
            }

            template <typename u_t>
            void set_value_impl(u_t&& v)
            {
                lock_guard<mutex> lg(mtx);
                if (ready)
                {
                    throw future_error(future_errc::promise_already_satisfied);
                }
                construct_at(ptr(), forward<u_t>(v));
                has_value = true;
                ready = true;
                cv.notify_all();
            }

            auto get_move() -> r_t
            {
                wait();
                if (exc)
                {
                    rethrow_exception(exc);
                }
                return move(*ptr());
            }

            auto get_cref() -> r_t const&
            {
                wait();
                if (exc)
                {
                    rethrow_exception(exc);
                }
                return *ptr();
            }
        };

        template <>
        struct future_state<void> : future_state_base
        {
            future_state() noexcept
            {
                destroy_self = &destroy_impl;
            }

            static void destroy_impl(future_state_base* b) noexcept
            {
                auto* self = static_cast<future_state*>(b);
                self->~future_state();
                luna::pal::heap_free(self, alignof(future_state));
            }

            void set_value_impl()
            {
                lock_guard<mutex> lg(mtx);
                if (ready)
                {
                    throw future_error(future_errc::promise_already_satisfied);
                }
                ready = true;
                cv.notify_all();
            }

            void get_void()
            {
                wait();
                if (exc)
                {
                    rethrow_exception(exc);
                }
            }
        };

        template <typename r_t>
        struct future_state<r_t&> : future_state_base
        {
            r_t* ptr_val = nullptr;

            future_state() noexcept
            {
                destroy_self = &destroy_impl;
            }

            static void destroy_impl(future_state_base* b) noexcept
            {
                auto* self = static_cast<future_state*>(b);
                self->~future_state();
                luna::pal::heap_free(self, alignof(future_state));
            }

            void set_value_impl(r_t& v)
            {
                lock_guard<mutex> lg(mtx);
                if (ready)
                {
                    throw future_error(future_errc::promise_already_satisfied);
                }
                ptr_val = addressof(v);
                ready = true;
                cv.notify_all();
            }

            auto get_ref() -> r_t&
            {
                wait();
                if (exc)
                {
                    rethrow_exception(exc);
                }
                return *ptr_val;
            }
        };

        template <typename r_t>
        [[nodiscard]] inline auto alloc_future_state() -> future_state<r_t>*
        {
            void* mem = luna::pal::heap_alloc(sizeof(future_state<r_t>), alignof(future_state<r_t>));
            if (!mem)
            {
                throw bad_alloc();
            }
            return construct_at(static_cast<future_state<r_t>*>(mem));
        }
    }

    template <typename r_t>
    class future;

    template <typename r_t>
    class shared_future
    {
      public:

        shared_future() noexcept = default;

        shared_future(shared_future const& other) noexcept
            : state_(other.state_)
        {
            if (state_)
            {
                state_->add_ref();
            }
        }

        shared_future(shared_future&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        shared_future(future<r_t>&& f) noexcept;

        ~shared_future()
        {
            if (state_)
            {
                state_->release();
            }
        }

        auto operator=(shared_future const& other) noexcept -> shared_future&
        {
            if (this != &other)
            {
                if (other.state_)
                {
                    other.state_->add_ref();
                }
                if (state_)
                {
                    state_->release();
                }
                state_ = other.state_;
            }
            return *this;
        }

        auto operator=(shared_future&& other) noexcept -> shared_future&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        [[nodiscard]] auto valid() const noexcept -> bool
        {
            return state_ != nullptr;
        }

        void wait() const
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->wait();
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto wait_for(chrono::duration<rep_t, period_t> const& rel_time) const -> future_status
        {
            return wait_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto wait_until(chrono::time_point<clock_t, dur_t> const& abs_time) const -> future_status
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            return state_->wait_until(abs_time);
        }

        auto get() const -> conditional_t<is_void_v<r_t>, void, conditional_t<is_reference_v<r_t>, r_t, r_t const&>>
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            if constexpr (is_void_v<r_t>)
            {
                state_->get_void();
            }
            else if constexpr (is_reference_v<r_t>)
            {
                return state_->get_ref();
            }
            else
            {
                return state_->get_cref();
            }
        }

      private:

        explicit shared_future(detail::future_state<r_t>* st) noexcept
            : state_(st)
        {
        }

        detail::future_state<r_t>* state_ = nullptr;
    };

    template <typename r_t>
    class future
    {
      public:

        future() noexcept = default;
        future(future const&) = delete;
        auto operator=(future const&) -> future& = delete;

        future(future&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        auto operator=(future&& other) noexcept -> future&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        ~future()
        {
            if (state_)
            {
                state_->release();
            }
        }

        [[nodiscard]] auto valid() const noexcept -> bool
        {
            return state_ != nullptr;
        }

        [[nodiscard]] auto share() noexcept -> shared_future<r_t>
        {
            return shared_future<r_t>(move(*this));
        }

        void wait() const
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->wait();
        }

        template <typename rep_t, typename period_t>
        [[nodiscard]] auto wait_for(chrono::duration<rep_t, period_t> const& rel_time) const -> future_status
        {
            return wait_until(chrono::steady_clock::now() + rel_time);
        }

        template <typename clock_t, typename dur_t>
        [[nodiscard]] auto wait_until(chrono::time_point<clock_t, dur_t> const& abs_time) const -> future_status
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            return state_->wait_until(abs_time);
        }

        auto get() -> r_t
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            detail::future_state<r_t>* st = state_;
            state_ = nullptr;
            struct release_guard
            {
                detail::future_state<r_t>* ptr = nullptr;
                ~release_guard() noexcept
                {
                    if (ptr)
                    {
                        ptr->release();
                    }
                }
            };
            release_guard rg;
            rg.ptr = st;
            if constexpr (is_void_v<r_t>)
            {
                st->get_void();
            }
            else if constexpr (is_reference_v<r_t>)
            {
                return st->get_ref();
            }
            else
            {
                return st->get_move();
            }
        }

      private:

        template <typename u_t>
        friend class promise;
        template <typename u_t>
        friend class shared_future;
        template <typename sig_t>
        friend class packaged_task;
        template <typename fn_t, typename... args_t>
        friend auto async(launch policy, fn_t&& fn, args_t&&... args);

        explicit future(detail::future_state<r_t>* st) noexcept
            : state_(st)
        {
        }

        detail::future_state<r_t>* state_ = nullptr;
    };

    template <typename r_t>
    shared_future<r_t>::shared_future(future<r_t>&& f) noexcept
        : state_(f.state_)
    {
        f.state_ = nullptr;
    }

    template <typename r_t>
    class promise
    {
      public:

        promise()
            : state_(detail::alloc_future_state<r_t>())
        {
        }

        promise(promise const&) = delete;
        auto operator=(promise const&) -> promise& = delete;

        promise(promise&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        auto operator=(promise&& other) noexcept -> promise&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->mark_broken();
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        ~promise()
        {
            if (state_)
            {
                state_->mark_broken();
                state_->release();
            }
        }

        void swap(promise& other) noexcept
        {
            std::swap(state_, other.state_);
        }

        [[nodiscard]] auto get_future() -> future<r_t>
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            lock_guard<mutex> lg(state_->mtx);
            if (state_->retrieved)
            {
                throw future_error(future_errc::future_already_retrieved);
            }
            state_->retrieved = true;
            state_->add_ref();
            return future<r_t>(state_);
        }

        void set_value(r_t const& val)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_value_impl(val);
        }

        void set_value(r_t&& val)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_value_impl(move(val));
        }

        void set_exception(exception_ptr p)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_exception_impl(move(p));
        }

      private:

        detail::future_state<r_t>* state_ = nullptr;
    };

    template <>
    class promise<void>
    {
      public:

        promise()
            : state_(detail::alloc_future_state<void>())
        {
        }

        promise(promise const&) = delete;
        auto operator=(promise const&) -> promise& = delete;

        promise(promise&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        auto operator=(promise&& other) noexcept -> promise&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->mark_broken();
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        ~promise()
        {
            if (state_)
            {
                state_->mark_broken();
                state_->release();
            }
        }

        void swap(promise& other) noexcept
        {
            std::swap(state_, other.state_);
        }

        [[nodiscard]] auto get_future() -> future<void>
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            lock_guard<mutex> lg(state_->mtx);
            if (state_->retrieved)
            {
                throw future_error(future_errc::future_already_retrieved);
            }
            state_->retrieved = true;
            state_->add_ref();
            return future<void>(state_);
        }

        void set_value()
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_value_impl();
        }

        void set_exception(exception_ptr p)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_exception_impl(move(p));
        }

      private:

        detail::future_state<void>* state_ = nullptr;
    };

    template <typename r_t>
    class promise<r_t&>
    {
      public:

        promise()
            : state_(detail::alloc_future_state<r_t&>())
        {
        }

        promise(promise const&) = delete;
        auto operator=(promise const&) -> promise& = delete;

        promise(promise&& other) noexcept
            : state_(other.state_)
        {
            other.state_ = nullptr;
        }

        auto operator=(promise&& other) noexcept -> promise&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->mark_broken();
                    state_->release();
                }
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        ~promise()
        {
            if (state_)
            {
                state_->mark_broken();
                state_->release();
            }
        }

        void swap(promise& other) noexcept
        {
            std::swap(state_, other.state_);
        }

        [[nodiscard]] auto get_future() -> future<r_t&>
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            lock_guard<mutex> lg(state_->mtx);
            if (state_->retrieved)
            {
                throw future_error(future_errc::future_already_retrieved);
            }
            state_->retrieved = true;
            state_->add_ref();
            return future<r_t&>(state_);
        }

        void set_value(r_t& val)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_value_impl(val);
        }

        void set_exception(exception_ptr p)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->set_exception_impl(move(p));
        }

      private:

        detail::future_state<r_t&>* state_ = nullptr;
    };

    template <typename sig_t>
    class packaged_task;

    template <typename r_t, typename... args_t>
    class packaged_task<r_t(args_t...)>
    {
      public:

        packaged_task() noexcept = default;

        template <typename fn_t>
            requires (!is_same_v<remove_cvref_t<fn_t>, packaged_task>)
        explicit packaged_task(fn_t&& fn)
            : fn_(forward<fn_t>(fn))
            , state_(detail::alloc_future_state<r_t>())
        {
        }

        packaged_task(packaged_task const&) = delete;
        auto operator=(packaged_task const&) -> packaged_task& = delete;

        packaged_task(packaged_task&& other) noexcept
            : fn_(move(other.fn_))
            , state_(other.state_)
        {
            other.state_ = nullptr;
        }

        auto operator=(packaged_task&& other) noexcept -> packaged_task&
        {
            if (this != &other)
            {
                if (state_)
                {
                    state_->mark_broken();
                    state_->release();
                }
                fn_ = move(other.fn_);
                state_ = other.state_;
                other.state_ = nullptr;
            }
            return *this;
        }

        ~packaged_task()
        {
            if (state_)
            {
                state_->mark_broken();
                state_->release();
            }
        }

        [[nodiscard]] auto valid() const noexcept -> bool
        {
            return state_ != nullptr;
        }

        [[nodiscard]] auto get_future() -> future<r_t>
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            lock_guard<mutex> lg(state_->mtx);
            if (state_->retrieved)
            {
                throw future_error(future_errc::future_already_retrieved);
            }
            state_->retrieved = true;
            state_->add_ref();
            return future<r_t>(state_);
        }

        void operator()(args_t... args)
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            try
            {
                if constexpr (is_void_v<r_t>)
                {
                    fn_(forward<args_t>(args)...);
                    state_->set_value_impl();
                }
                else
                {
                    state_->set_value_impl(fn_(forward<args_t>(args)...));
                }
            }
            catch (...)
            {
                state_->set_exception_impl(current_exception());
            }
        }

        void reset()
        {
            if (!state_)
            {
                throw future_error(future_errc::no_state);
            }
            state_->mark_broken();
            state_->release();
            state_ = detail::alloc_future_state<r_t>();
        }

      private:

        move_only_function<r_t(args_t...)> fn_;
        detail::future_state<r_t>* state_ = nullptr;
    };

    template <typename fn_t, typename... args_t>
    [[nodiscard]] inline auto async(launch policy, fn_t&& fn, args_t&&... args)
    {
        using r_t = invoke_result_t<decay_t<fn_t>, decay_t<args_t>...>;
        using tup_t = tuple<decay_t<fn_t>, decay_t<args_t>...>;
        struct async_state final : detail::future_state<r_t>
        {
            tup_t task;

            explicit async_state(tup_t&& t)
                : task(move(t))
            {
                this->destroy_self = &destroy_async;
            }

            static void destroy_async(detail::future_state_base* b) noexcept
            {
                auto* self = static_cast<async_state*>(b);
                self->~async_state();
                luna::pal::heap_free(self, alignof(async_state));
            }

            static void run_impl(detail::future_state_base* b) noexcept
            {
                auto* self = static_cast<async_state*>(b);
                try
                {
                    if constexpr (is_void_v<r_t>)
                    {
                        apply([](auto& f, auto&... a)
                        {
                            invoke(move(f), move(a)...);
                        }, self->task);
                        self->set_value_impl();
                    }
                    else
                    {
                        auto val = apply([](auto& f, auto&... a) -> r_t
                        {
                            return invoke(move(f), move(a)...);
                        }, self->task);
                        self->set_value_impl(move(val));
                    }
                }
                catch (...)
                {
                    self->set_exception_impl(current_exception());
                }
            }

            static void thread_entry(void* p) noexcept
            {
                auto* self = static_cast<async_state*>(p);
                run_impl(self);
                self->release();
            }
        };

        void* mem = luna::pal::heap_alloc(sizeof(async_state), alignof(async_state));
        if (!mem)
        {
            throw bad_alloc();
        }
        auto* st = construct_at(
            static_cast<async_state*>(mem),
            tup_t(forward<fn_t>(fn), forward<args_t>(args)...)
        );
        st->retrieved = true;
        if ((static_cast<unsigned int>(policy) & static_cast<unsigned int>(launch::async)) != 0u)
        {
            st->add_ref();
            luna::pal::thread_handle th = luna::pal::thread_spawn(&async_state::thread_entry, st);
            if (th.valid())
            {
                (void)luna::pal::thread_detach(th);
                return future<r_t>(st);
            }
            st->release();
        }
        st->deferred = true;
        st->run_deferred = &async_state::run_impl;
        return future<r_t>(st);
    }

    template <typename fn_t, typename... args_t>
    [[nodiscard]] inline auto async(fn_t&& fn, args_t&&... args)
    {
        return async(launch::async | launch::deferred, forward<fn_t>(fn), forward<args_t>(args)...);
    }

    // === <rcu> (C++26 P2545R4) ===

    namespace detail
    {
        struct rcu_node
        {
            rcu_node* next = nullptr;
            void (*retire_fn)(rcu_node*) noexcept = nullptr;
        };
    }

    class rcu_domain
    {
      public:

        rcu_domain() noexcept = default;
        rcu_domain(rcu_domain const&) = delete;
        auto operator=(rcu_domain const&) -> rcu_domain& = delete;

        void lock() noexcept
        {
            lock_guard<mutex> lg(mtx_);
            ++readers_;
        }

        [[nodiscard]] auto try_lock() noexcept -> bool
        {
            lock_guard<mutex> lg(mtx_);
            ++readers_;
            return true;
        }

        void unlock() noexcept
        {
            bool notify = false;
            {
                lock_guard<mutex> lg(mtx_);
                if (readers_ > 0u)
                {
                    --readers_;
                }
                if (readers_ == 0u)
                {
                    notify = true;
                }
            }
            if (notify)
            {
                cv_.notify_all();
            }
        }

        void synchronize() noexcept
        {
            unique_lock<mutex> lk(mtx_);
            cv_.wait(lk, [this]() noexcept -> bool
            {
                return readers_ == 0u;
            });
        }

        void retire_node(detail::rcu_node* n) noexcept
        {
            lock_guard<mutex> lg(mtx_);
            n->next = head_;
            head_ = n;
        }

        void barrier() noexcept
        {
            for (;;)
            {
                detail::rcu_node* batch = nullptr;
                {
                    unique_lock<mutex> lk(mtx_);
                    cv_.wait(lk, [this]() noexcept -> bool
                    {
                        return readers_ == 0u;
                    });
                    batch = head_;
                    head_ = nullptr;
                }
                if (!batch)
                {
                    return;
                }
                while (batch)
                {
                    detail::rcu_node* cur = batch;
                    batch = batch->next;
                    cur->retire_fn(cur);
                }
            }
        }

      private:

        mutex mtx_ = mutex();
        condition_variable cv_ = condition_variable();
        unsigned int readers_ = 0u;
        detail::rcu_node* head_ = nullptr;
    };

    [[nodiscard]] inline auto rcu_default_domain() noexcept -> rcu_domain&
    {
        static rcu_domain dom;
        return dom;
    }

    inline void rcu_synchronize(rcu_domain& dom = rcu_default_domain()) noexcept
    {
        dom.synchronize();
    }

    inline void rcu_barrier(rcu_domain& dom = rcu_default_domain()) noexcept
    {
        dom.barrier();
    }

    template <typename t, typename d_t = default_delete<t>>
    class rcu_obj_base : private detail::rcu_node
    {
      public:

        void retire(d_t d = d_t(), rcu_domain& dom = rcu_default_domain()) noexcept
        {
            deleter_ = move(d);
            this->retire_fn = &do_retire;
            dom.retire_node(this);
        }

      protected:

        rcu_obj_base() noexcept = default;
        rcu_obj_base(rcu_obj_base const&) = default;
        auto operator=(rcu_obj_base const&) -> rcu_obj_base& = default;
        rcu_obj_base(rcu_obj_base&&) = default;
        auto operator=(rcu_obj_base&&) -> rcu_obj_base& = default;
        ~rcu_obj_base() = default;

      private:

        static void do_retire(detail::rcu_node* n) noexcept
        {
            auto* base = static_cast<rcu_obj_base*>(n);
            auto* obj = static_cast<t*>(base);
            base->deleter_(obj);
        }

        d_t deleter_ = d_t();
    };

    template <typename t, typename d_t = default_delete<t>>
    inline void rcu_retire(
        t* p,
        d_t d = d_t(),
        rcu_domain& dom = rcu_default_domain()
    )
    {
        if (!p)
        {
            return;
        }
        struct wrapper final : detail::rcu_node
        {
            t* ptr = nullptr;
            d_t del;

            wrapper(t* pv, d_t dv) noexcept
                : ptr(pv)
                , del(move(dv))
            {
                this->retire_fn = &run;
            }

            static void run(detail::rcu_node* n) noexcept
            {
                auto* w = static_cast<wrapper*>(n);
                w->del(w->ptr);
                w->~wrapper();
                luna::pal::heap_free(w, alignof(wrapper));
            }
        };
        void* mem = luna::pal::heap_alloc(sizeof(wrapper), alignof(wrapper));
        if (!mem)
        {
            dom.synchronize();
            d(p);
            return;
        }
        auto* w = construct_at(static_cast<wrapper*>(mem), p, move(d));
        dom.retire_node(w);
    }

    // === <hazard_pointer> (C++26 P2530R3) ===

    namespace detail
    {
        struct hp_slot
        {
            atomic<void const*> ptr = atomic<void const*>(nullptr);
            atomic<unsigned int> active = atomic<unsigned int>(0u);
            hp_slot* next = nullptr;
        };

        struct hp_retired_node
        {
            void* obj = nullptr;
            void (*destroy_fn)(void*) noexcept = nullptr;
            hp_retired_node* next = nullptr;
        };

        struct hp_registry
        {
            mutex mtx = mutex();
            hp_slot* slots = nullptr;
            hp_retired_node* retired = nullptr;

            [[nodiscard]] auto acquire_slot() noexcept -> hp_slot*
            {
                lock_guard<mutex> lg(mtx);
                for (hp_slot* s = slots; s != nullptr; s = s->next)
                {
                    unsigned int exp = 0u;
                    if (s->active.compare_exchange_strong(exp, 1u, memory_order_acq_rel))
                    {
                        s->ptr.store(nullptr, memory_order_release);
                        return s;
                    }
                }
                void* mem = luna::pal::heap_alloc(sizeof(hp_slot), alignof(hp_slot));
                if (!mem)
                {
                    return nullptr;
                }
                auto* s = construct_at(static_cast<hp_slot*>(mem));
                s->active.store(1u, memory_order_relaxed);
                s->next = slots;
                slots = s;
                return s;
            }

            void release_slot(hp_slot* s) noexcept
            {
                if (!s)
                {
                    return;
                }
                s->ptr.store(nullptr, memory_order_release);
                s->active.store(0u, memory_order_release);
                reclaim();
            }

            [[nodiscard]] auto is_protected(void const* obj) noexcept -> bool
            {
                for (hp_slot* s = slots; s != nullptr; s = s->next)
                {
                    if (s->active.load(memory_order_acquire) != 0u
                        && s->ptr.load(memory_order_acquire) == obj)
                    {
                        return true;
                    }
                }
                return false;
            }

            void retire(void* obj, void (*destroy_fn)(void*) noexcept) noexcept
            {
                lock_guard<mutex> lg(mtx);
                if (!is_protected(obj))
                {
                    destroy_fn(obj);
                    return;
                }
                void* mem = luna::pal::heap_alloc(sizeof(hp_retired_node), alignof(hp_retired_node));
                if (!mem)
                {
                    return;
                }
                auto* n = construct_at(static_cast<hp_retired_node*>(mem));
                n->obj = obj;
                n->destroy_fn = destroy_fn;
                n->next = retired;
                retired = n;
            }

            void reclaim() noexcept
            {
                hp_retired_node* to_delete = nullptr;
                {
                    lock_guard<mutex> lg(mtx);
                    hp_retired_node* prev = nullptr;
                    hp_retired_node* cur = retired;
                    while (cur)
                    {
                        hp_retired_node* nxt = cur->next;
                        if (!is_protected(cur->obj))
                        {
                            if (prev)
                            {
                                prev->next = nxt;
                            }
                            else
                            {
                                retired = nxt;
                            }
                            cur->next = to_delete;
                            to_delete = cur;
                        }
                        else
                        {
                            prev = cur;
                        }
                        cur = nxt;
                    }
                }
                while (to_delete)
                {
                    hp_retired_node* cur = to_delete;
                    to_delete = cur->next;
                    cur->destroy_fn(cur->obj);
                    luna::pal::heap_free(cur, alignof(hp_retired_node));
                }
            }
        };

        [[nodiscard]] inline auto get_hp_registry() noexcept -> hp_registry&
        {
            static hp_registry reg;
            return reg;
        }
    }

    class hazard_pointer
    {
      public:

        constexpr hazard_pointer() noexcept = default;

        hazard_pointer(hazard_pointer&& other) noexcept
            : slot_(other.slot_)
        {
            other.slot_ = nullptr;
        }

        auto operator=(hazard_pointer&& other) noexcept -> hazard_pointer&
        {
            if (this != &other)
            {
                if (slot_)
                {
                    detail::get_hp_registry().release_slot(slot_);
                }
                slot_ = other.slot_;
                other.slot_ = nullptr;
            }
            return *this;
        }

        ~hazard_pointer()
        {
            if (slot_)
            {
                detail::get_hp_registry().release_slot(slot_);
            }
        }

        hazard_pointer(hazard_pointer const&) = delete;
        auto operator=(hazard_pointer const&) -> hazard_pointer& = delete;

        [[nodiscard]] auto empty() const noexcept -> bool
        {
            return slot_ == nullptr;
        }

        template <typename t>
        auto protect(atomic<t*> const& src) noexcept -> t*
        {
            t* ptr = src.load(memory_order_relaxed);
            while (!try_protect(ptr, src))
            {
            }
            return ptr;
        }

        template <typename t>
        auto try_protect(t*& ptr, atomic<t*> const& src) noexcept -> bool
        {
            if (!slot_)
            {
                ptr = nullptr;
                return false;
            }
            t* p = ptr;
            slot_->ptr.store(p, memory_order_seq_cst);
            t* cur = src.load(memory_order_acquire);
            if (p != cur)
            {
                ptr = cur;
                slot_->ptr.store(nullptr, memory_order_release);
                return false;
            }
            return true;
        }

        void reset_protection(nullptr_t = nullptr) noexcept
        {
            if (slot_)
            {
                slot_->ptr.store(nullptr, memory_order_release);
            }
        }

        template <typename t>
        void reset_protection(t const* ptr) noexcept
        {
            if (slot_)
            {
                slot_->ptr.store(ptr, memory_order_release);
            }
        }

        void swap(hazard_pointer& other) noexcept
        {
            std::swap(slot_, other.slot_);
        }

      private:

        friend auto make_hazard_pointer() -> hazard_pointer;

        explicit hazard_pointer(detail::hp_slot* s) noexcept
            : slot_(s)
        {
        }

        detail::hp_slot* slot_ = nullptr;
    };

    [[nodiscard]] inline auto make_hazard_pointer() -> hazard_pointer
    {
        return hazard_pointer(detail::get_hp_registry().acquire_slot());
    }

    inline void swap(hazard_pointer& a, hazard_pointer& b) noexcept
    {
        a.swap(b);
    }

    template <typename t, typename d_t = default_delete<t>>
    class hazard_pointer_obj_base
    {
      public:

        void retire(d_t d = d_t()) noexcept
        {
            (void)d;
            detail::get_hp_registry().retire(static_cast<t*>(this), &destroy_obj);
        }

      protected:

        hazard_pointer_obj_base() noexcept = default;
        hazard_pointer_obj_base(hazard_pointer_obj_base const&) = default;
        auto operator=(hazard_pointer_obj_base const&) -> hazard_pointer_obj_base& = default;
        hazard_pointer_obj_base(hazard_pointer_obj_base&&) = default;
        auto operator=(hazard_pointer_obj_base&&) -> hazard_pointer_obj_base& = default;
        ~hazard_pointer_obj_base() = default;

      private:

        static void destroy_obj(void* p) noexcept
        {
            d_t()(static_cast<t*>(p));
        }
    };

    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard macro/constant"
    inline constexpr bool ATOMIC_FLAG_INIT = false;
}
