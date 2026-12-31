/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.placement;
export import std.utility;
import pal.memory;
import pal.runtime;
import pal.io;
import pal.thread;

export namespace std
{
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr size_t hardware_destructive_interference_size = 64;
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr size_t hardware_constructive_interference_size = 64;

    using new_handler = void (*)();
    using terminate_handler = void (*)();

    template <class t>
    [[nodiscard]] constexpr auto launder(t* p) noexcept -> t*
    {
        return __builtin_launder(p);
    }

    class exception
    {
      public:

        constexpr exception() noexcept = default;
        constexpr exception(exception const&) noexcept = default;
        constexpr auto operator=(exception const&) noexcept -> exception& = default;
        constexpr virtual ~exception() noexcept = default;

        [[nodiscard]] constexpr virtual auto what() const noexcept -> char const*
        {
            return "std::exception";
        }
    };

    class bad_exception : public exception
    {
      public:

        constexpr bad_exception() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_exception";
        }
    };

    class bad_alloc : public exception
    {
      public:

        constexpr bad_alloc() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_alloc";
        }
    };

    class bad_array_new_length : public bad_alloc
    {
      public:

        constexpr bad_array_new_length() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_array_new_length";
        }
    };

    class bad_cast : public exception
    {
      public:

        constexpr bad_cast() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_cast";
        }
    };

    class bad_typeid : public exception
    {
      public:

        constexpr bad_typeid() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_typeid";
        }
    };
}

namespace luna::ex_detail
{
    inline luna::uptr active_new_handler = 0;

    [[nodiscard]] constexpr auto cstr_len_const(char const* s) noexcept -> std::size_t
    {
        if (s == nullptr)
        {
            return 0;
        }
        std::size_t n = 0;
        while (s[n] != '\0')
        {
            ++n;
        }
        return n;
    }

    [[nodiscard]] inline auto cstr_len(char const* s) noexcept -> std::size_t
    {
        if (s == nullptr)
        {
            return 0;
        }
        std::size_t n = 0;
        while (s[n] != '\0')
        {
            ++n;
        }
        return n;
    }

    [[nodiscard]] inline auto cstr_cmp(char const* a, char const* b) noexcept -> int
    {
        if (a == b)
        {
            return 0;
        }
        if (a == nullptr)
        {
            return -1;
        }
        if (b == nullptr)
        {
            return 1;
        }
        std::size_t i = 0;
        while (a[i] != '\0' && b[i] != '\0')
        {
            if (a[i] != b[i])
            {
                return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[i]) ? -1 : 1;
            }
            ++i;
        }
        if (a[i] == b[i])
        {
            return 0;
        }
        return a[i] == '\0' ? -1 : 1;
    }

    struct ref_msg
    {
        std::uint32_t refs = 1;
        std::size_t len = 0;
        char data[1];
    };

    class shared_what
    {
      public:

        constexpr shared_what() noexcept = default;

        explicit constexpr shared_what(char const* lit) noexcept
            : literal_(lit != nullptr ? lit : "")
        {
        }

        static auto from_cstr_copy(char const* s) noexcept -> shared_what
        {
            shared_what out;
            if (s == nullptr)
            {
                out.literal_ = "";
                return out;
            }
            std::size_t n = cstr_len(s);
            void* mem = luna::pal::heap_alloc(sizeof(ref_msg) + n, 8u);
            if (mem == nullptr)
            {
                out.literal_ = "";
                return out;
            }
            auto* blk = static_cast<ref_msg*>(mem);
            blk->refs = 1u;
            blk->len = n;
            luna::pal::copy_bytes(blk->data, s, n);
            blk->data[n] = '\0';
            out.heap_ = blk;
            out.literal_ = blk->data;
            return out;
        }

        constexpr shared_what(shared_what const& other) noexcept
            : literal_(other.literal_)
            , heap_(other.heap_)
        {
            if (heap_ != nullptr)
            {
                __atomic_add_fetch(&heap_->refs, 1u, __ATOMIC_RELAXED);
            }
        }

        constexpr shared_what(shared_what&& other) noexcept
            : literal_(other.literal_)
            , heap_(other.heap_)
        {
            other.literal_ = "";
            other.heap_ = nullptr;
        }

        constexpr auto operator=(shared_what const& other) noexcept -> shared_what&
        {
            if (this != &other)
            {
                release();
                literal_ = other.literal_;
                heap_ = other.heap_;
                if (heap_ != nullptr)
                {
                    __atomic_add_fetch(&heap_->refs, 1u, __ATOMIC_RELAXED);
                }
            }
            return *this;
        }

        constexpr auto operator=(shared_what&& other) noexcept -> shared_what&
        {
            if (this != &other)
            {
                release();
                literal_ = other.literal_;
                heap_ = other.heap_;
                other.literal_ = "";
                other.heap_ = nullptr;
            }
            return *this;
        }

        constexpr ~shared_what() noexcept
        {
            release();
        }

        [[nodiscard]] constexpr auto c_str() const noexcept -> char const*
        {
            return literal_ != nullptr ? literal_ : "";
        }

      private:

        constexpr auto release() noexcept -> void
        {
            if (heap_ != nullptr)
            {
                if (__atomic_sub_fetch(&heap_->refs, 1u, __ATOMIC_ACQ_REL) == 0u)
                {
                    luna::pal::heap_free(heap_, 8u);
                }
                heap_ = nullptr;
            }
            literal_ = "";
        }

        char const* literal_ = "";
        ref_msg* heap_ = nullptr;
    };

    struct ex_control
    {
        std::uint32_t refs = 1u;
        void* payload = nullptr;
        void (*rethrow_fn)(void const*) = nullptr;
        void (*destroy_fn)(void*) noexcept = nullptr;
        std::size_t payload_align = 16u;
    };

    inline std::uint32_t tls_ex_slot = ~0u;
    inline std::uint32_t tls_uncaught_slot = ~0u;

    [[nodiscard]] inline auto ensure_tls_slot(std::uint32_t& slot_word) noexcept -> luna::pal::tls_slot
    {
        std::uint32_t idx = __atomic_load_n(&slot_word, __ATOMIC_ACQUIRE);
        if (idx == ~0u)
        {
            luna::pal::tls_slot allocated;
            if (luna::pal::pal_ok(luna::pal::tls_alloc(allocated)) && allocated.valid())
            {
                std::uint32_t expected = ~0u;
                std::uint32_t desired = allocated.index;
                if (__atomic_compare_exchange(
                    &slot_word,
                    &expected,
                    &desired,
                    false,
                    __ATOMIC_ACQ_REL,
                    __ATOMIC_ACQUIRE
                ))
                {
                    idx = allocated.index;
                }
                else
                {
                    (void)luna::pal::tls_free(allocated);
                    idx = expected;
                }
            }
        }
        luna::pal::tls_slot out;
        out.index = idx;
        return out;
    }

    [[nodiscard]] inline auto tls_get_current() noexcept -> ex_control*
    {
        std::uint32_t idx = __atomic_load_n(&tls_ex_slot, __ATOMIC_ACQUIRE);
        if (idx == ~0u)
        {
            return nullptr;
        }
        luna::pal::tls_slot slot;
        slot.index = idx;
        return static_cast<ex_control*>(luna::pal::tls_get(slot));
    }

    [[nodiscard]] inline auto tls_get_uncaught() noexcept -> int
    {
        std::uint32_t idx = __atomic_load_n(&tls_uncaught_slot, __ATOMIC_ACQUIRE);
        if (idx == ~0u)
        {
            return 0;
        }
        luna::pal::tls_slot slot;
        slot.index = idx;
        return static_cast<int>(reinterpret_cast<std::intptr_t>(luna::pal::tls_get(slot)));
    }

    inline auto tls_set_current(ex_control* c) noexcept -> void
    {
        luna::pal::tls_slot slot = ensure_tls_slot(tls_ex_slot);
        if (!slot.valid())
        {
            return;
        }
        if (c != nullptr)
        {
            __atomic_add_fetch(&c->refs, 1u, __ATOMIC_RELAXED);
        }
        ex_control* old = static_cast<ex_control*>(luna::pal::tls_get(slot));
        (void)luna::pal::tls_set(slot, static_cast<void*>(c));
        if (old != nullptr)
        {
            if (__atomic_sub_fetch(&old->refs, 1u, __ATOMIC_ACQ_REL) == 0u)
            {
                if (old->payload != nullptr && old->destroy_fn != nullptr)
                {
                    old->destroy_fn(old->payload);
                }
                if (old->payload != nullptr)
                {
                    luna::pal::heap_free(old->payload, old->payload_align);
                }
                luna::pal::heap_free(old, 16u);
            }
        }
    }
}

namespace std
{
    struct ex_ptr_access;
}

export namespace std
{
    inline auto set_new_handler(new_handler handler) noexcept -> new_handler
    {
        luna::uptr prev = __atomic_exchange_n(
            &luna::ex_detail::active_new_handler,
            reinterpret_cast<luna::uptr>(handler),
            __ATOMIC_ACQ_REL
        );
        return reinterpret_cast<new_handler>(prev);
    }

    [[nodiscard]] inline auto get_new_handler() noexcept -> new_handler
    {
        luna::uptr cur = __atomic_load_n(
            &luna::ex_detail::active_new_handler,
            __ATOMIC_ACQUIRE
        );
        return reinterpret_cast<new_handler>(cur);
    }

    inline auto set_terminate(terminate_handler handler) noexcept -> terminate_handler
    {
        return reinterpret_cast<terminate_handler>(
            luna::pal::set_terminate_handler(reinterpret_cast<luna::pal::terminate_fn>(handler))
        );
    }

    [[nodiscard]] inline auto get_terminate() noexcept -> terminate_handler
    {
        return reinterpret_cast<terminate_handler>(luna::pal::get_terminate_handler());
    }

    [[noreturn]] inline auto terminate() noexcept -> void
    {
        luna::pal::terminate_now();
        for (;;)
        {
        }
    }

    [[nodiscard]] inline auto uncaught_exceptions() noexcept -> int
    {
        return luna::ex_detail::tls_get_uncaught();
    }

    class exception_ptr
    {
      public:

        constexpr exception_ptr() noexcept = default;
        constexpr exception_ptr(nullptr_t) noexcept
        {
        }

        exception_ptr(exception_ptr const& other) noexcept
            : ptr_(other.ptr_)
        {
            if (ptr_ != nullptr)
            {
                __atomic_add_fetch(&ptr_->refs, 1u, __ATOMIC_RELAXED);
            }
        }

        exception_ptr(exception_ptr&& other) noexcept
            : ptr_(other.ptr_)
        {
            other.ptr_ = nullptr;
        }

        ~exception_ptr() noexcept
        {
            reset();
        }

        auto operator=(exception_ptr const& other) noexcept -> exception_ptr&
        {
            if (this != &other)
            {
                if (other.ptr_ != nullptr)
                {
                    __atomic_add_fetch(&other.ptr_->refs, 1u, __ATOMIC_RELAXED);
                }
                reset();
                ptr_ = other.ptr_;
            }
            return *this;
        }

        auto operator=(exception_ptr&& other) noexcept -> exception_ptr&
        {
            if (this != &other)
            {
                reset();
                ptr_ = other.ptr_;
                other.ptr_ = nullptr;
            }
            return *this;
        }

        auto operator=(nullptr_t) noexcept -> exception_ptr&
        {
            reset();
            return *this;
        }

        auto swap(exception_ptr& other) noexcept -> void
        {
            auto* tmp = ptr_;
            ptr_ = other.ptr_;
            other.ptr_ = tmp;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] friend constexpr bool operator==(
            exception_ptr const& a,
            exception_ptr const& b
        ) noexcept
        {
            return a.ptr_ == b.ptr_;
        }

        [[nodiscard]] friend constexpr bool operator==(
            exception_ptr const& a,
            nullptr_t
        ) noexcept
        {
            return a.ptr_ == nullptr;
        }

      private:

        auto reset() noexcept -> void
        {
            if (ptr_ != nullptr)
            {
                if (__atomic_sub_fetch(&ptr_->refs, 1u, __ATOMIC_ACQ_REL) == 0u)
                {
                    if (ptr_->payload != nullptr && ptr_->destroy_fn != nullptr)
                    {
                        ptr_->destroy_fn(ptr_->payload);
                    }
                    if (ptr_->payload != nullptr)
                    {
                        luna::pal::heap_free(ptr_->payload, ptr_->payload_align);
                    }
                    luna::pal::heap_free(ptr_, 16u);
                }
                ptr_ = nullptr;
            }
        }

        friend struct ex_ptr_access;

        luna::ex_detail::ex_control* ptr_ = nullptr;
    };

    inline auto swap(exception_ptr& a, exception_ptr& b) noexcept -> void
    {
        a.swap(b);
    }
}

namespace std
{
    struct ex_ptr_access
    {
        [[nodiscard]] static auto from_control(luna::ex_detail::ex_control* p) noexcept -> exception_ptr
        {
            exception_ptr out;
            if (p != nullptr)
            {
                __atomic_add_fetch(&p->refs, 1u, __ATOMIC_RELAXED);
                out.ptr_ = p;
            }
            return out;
        }

        [[nodiscard]] static auto wrap_new(luna::ex_detail::ex_control* p) noexcept -> exception_ptr
        {
            exception_ptr out;
            out.ptr_ = p;
            return out;
        }

        [[nodiscard]] static auto get_control(exception_ptr const& ep) noexcept -> luna::ex_detail::ex_control*
        {
            return ep.ptr_;
        }
    };
}

export namespace std
{
    template <class e>
    [[nodiscard]] inline auto make_exception_ptr(e ex) noexcept -> exception_ptr
    {
        constexpr size_t al = alignof(e) < 16u ? 16u : alignof(e);
        void* obj_mem = luna::pal::heap_alloc(sizeof(e), al);
        if (obj_mem == nullptr)
        {
            return exception_ptr();
        }
        void* cb_mem = luna::pal::heap_alloc(sizeof(luna::ex_detail::ex_control), 16u);
        if (cb_mem == nullptr)
        {
            luna::pal::heap_free(obj_mem, al);
            return exception_ptr();
        }
        ::new (obj_mem) e(std::move(ex));
        auto* cb = static_cast<luna::ex_detail::ex_control*>(cb_mem);
        cb->refs = 1u;
        cb->payload = obj_mem;
        cb->payload_align = al;
        cb->rethrow_fn = [](void const* p)
        {
            throw *static_cast<e const*>(p);
        };
        cb->destroy_fn = [](void* p) noexcept
        {
            static_cast<e*>(p)->~e();
        };
        return ex_ptr_access::wrap_new(cb);
    }

    [[nodiscard]] inline auto current_exception() noexcept -> exception_ptr
    {
        return ex_ptr_access::from_control(luna::ex_detail::tls_get_current());
    }

    [[noreturn]] inline auto rethrow_exception(exception_ptr p) -> void
    {
        auto* ctrl = ex_ptr_access::get_control(p);
        if (ctrl == nullptr || ctrl->rethrow_fn == nullptr)
        {
            terminate();
        }
        luna::ex_detail::tls_set_current(ctrl);
        ctrl->rethrow_fn(ctrl->payload);
        terminate();
    }

    template <class e>
    [[noreturn]] inline auto throw_exception(e ex) -> void
    {
        exception_ptr ep = make_exception_ptr(std::move(ex));
        if (ep)
        {
            rethrow_exception(std::move(ep));
        }
        terminate();
    }

    class nested_exception
    {
      public:

        nested_exception() noexcept
            : nested_(current_exception())
        {
        }

        nested_exception(nested_exception const&) noexcept = default;
        auto operator=(nested_exception const&) noexcept -> nested_exception& = default;
        virtual ~nested_exception() noexcept = default;

        [[noreturn]] auto rethrow_nested() const -> void
        {
            if (nested_)
            {
                rethrow_exception(nested_);
            }
            terminate();
        }

        [[nodiscard]] auto nested_ptr() const noexcept -> exception_ptr
        {
            return nested_;
        }

      private:

        exception_ptr nested_;
    };

    template <class t>
    [[noreturn]] auto throw_with_nested(t&& obj) -> void
    {
        using d = decay_t<t>;
        if constexpr (is_class_v<d> && !is_final_v<d> && !is_base_of_v<nested_exception, d>)
        {
            struct derived : d, nested_exception
            {
                explicit derived(t&& x)
                    : d(std::forward<t>(x))
                {
                }
            };
            throw derived(std::forward<t>(obj));
        }
        else
        {
            throw std::forward<t>(obj);
        }
    }

    template <class e>
    auto rethrow_if_nested(e const& ex) -> void
    {
        if constexpr (is_polymorphic_v<e>)
        {
            if (auto const* np = dynamic_cast<nested_exception const*>(__builtin_addressof(ex)))
            {
                np->rethrow_nested();
            }
        }
    }

    class logic_error : public exception
    {
      public:

        explicit constexpr logic_error(char const* msg) noexcept
            : msg_(msg != nullptr ? msg : "std::logic_error")
        {
        }

        template <class str_t>
            requires (!is_same_v<remove_cvref_t<str_t>, logic_error>)
                && (!is_convertible_v<str_t, char const*>)
                && requires(str_t const& s)
                {
                    {
                        s.c_str()
                    } -> convertible_to<char const*>;
                }
        explicit logic_error(str_t const& msg) noexcept
            : msg_(luna::ex_detail::shared_what::from_cstr_copy(msg.c_str()))
        {
        }

        logic_error(logic_error const&) noexcept = default;
        auto operator=(logic_error const&) noexcept -> logic_error& = default;
        constexpr ~logic_error() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return msg_.c_str();
        }

      private:

        luna::ex_detail::shared_what msg_;
    };

    class domain_error : public logic_error
    {
      public:

        using logic_error::logic_error;
    };

    class invalid_argument : public logic_error
    {
      public:

        using logic_error::logic_error;
    };

    class length_error : public logic_error
    {
      public:

        using logic_error::logic_error;
    };

    class out_of_range : public logic_error
    {
      public:

        using logic_error::logic_error;
    };

    class runtime_error : public exception
    {
      public:

        explicit constexpr runtime_error(char const* msg) noexcept
            : msg_(msg != nullptr ? msg : "std::runtime_error")
        {
        }

        template <class str_t>
            requires (!is_same_v<remove_cvref_t<str_t>, runtime_error>)
                && (!is_convertible_v<str_t, char const*>)
                && requires(str_t const& s)
                {
                    {
                        s.c_str()
                    } -> convertible_to<char const*>;
                }
        explicit runtime_error(str_t const& msg) noexcept
            : msg_(luna::ex_detail::shared_what::from_cstr_copy(msg.c_str()))
        {
        }

        runtime_error(runtime_error const&) noexcept = default;
        auto operator=(runtime_error const&) noexcept -> runtime_error& = default;
        constexpr ~runtime_error() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return msg_.c_str();
        }

      private:

        luna::ex_detail::shared_what msg_;
    };

    class range_error : public runtime_error
    {
      public:

        using runtime_error::runtime_error;
    };

    class overflow_error : public runtime_error
    {
      public:

        using runtime_error::runtime_error;
    };

    class underflow_error : public runtime_error
    {
      public:

        using runtime_error::runtime_error;
    };

    class type_info
    {
      public:

        type_info(type_info const&) = delete;
        auto operator=(type_info const&) -> type_info& = delete;

        [[nodiscard]] auto name() const noexcept -> char const*
        {
            if (name_off_ == 0)
            {
                return "";
            }
            return reinterpret_cast<char const*>(&name_off_) + name_off_;
        }

        [[nodiscard]] auto hash_code() const noexcept -> size_t
        {
            return static_cast<size_t>(hash_);
        }

        [[nodiscard]] auto before(type_info const& rhs) const noexcept -> bool
        {
            if (hash_ != rhs.hash_)
            {
                return hash_ < rhs.hash_;
            }
            return luna::ex_detail::cstr_cmp(name(), rhs.name()) < 0;
        }

        [[nodiscard]] auto operator==(type_info const& rhs) const noexcept -> bool
        {
            if (this == &rhs)
            {
                return true;
            }
            return hash_ == rhs.hash_ && luna::ex_detail::cstr_cmp(name(), rhs.name()) == 0;
        }

      protected:

        constexpr type_info() noexcept = default;

      private:

        uint64_t hash_ = 0;
        int32_t name_off_ = 0;
        uint16_t kind_ = 0;
        uint16_t flags_ = 0;
    };

    class type_index
    {
      public:

        type_index(type_info const& rhs) noexcept
            : target_(&rhs)
        {
        }

        [[nodiscard]] auto operator==(type_index const& rhs) const noexcept -> bool
        {
            return *target_ == *rhs.target_;
        }

        [[nodiscard]] auto operator<=>(type_index const& rhs) const noexcept -> strong_ordering
        {
            if (*target_ == *rhs.target_)
            {
                return strong_ordering::equal;
            }
            return target_->before(*rhs.target_) ? strong_ordering::less : strong_ordering::greater;
        }

        [[nodiscard]] auto hash_code() const noexcept -> size_t
        {
            return target_->hash_code();
        }

        [[nodiscard]] auto name() const noexcept -> char const*
        {
            return target_->name();
        }

      private:

        type_info const* target_ = nullptr;
    };

    enum class errc : int
    {
        address_family_not_supported = 97,
        address_in_use = 98,
        address_not_available = 99,
        already_connected = 106,
        argument_list_too_long = 7,
        argument_out_of_domain = 33,
        bad_address = 14,
        bad_file_descriptor = 9,
        bad_message = 74,
        broken_pipe = 32,
        connection_aborted = 103,
        connection_already_in_progress = 114,
        connection_refused = 111,
        connection_reset = 104,
        cross_device_link = 18,
        destination_address_required = 89,
        device_or_resource_busy = 16,
        directory_not_empty = 39,
        executable_format_error = 8,
        file_exists = 17,
        file_too_large = 27,
        filename_too_long = 36,
        function_not_supported = 38,
        host_unreachable = 113,
        identifier_removed = 43,
        illegal_byte_sequence = 84,
        // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
        inappropriate_io_control_operation = 25,
        interrupted = 4,
        invalid_argument = 22,
        invalid_seek = 29,
        io_error = 5,
        is_a_directory = 21,
        message_size = 90,
        network_down = 100,
        network_reset = 102,
        network_unreachable = 101,
        no_buffer_space = 105,
        no_child_process = 10,
        no_link = 67,
        no_lock_available = 37,
        no_message = 42,
        no_protocol_option = 92,
        no_space_on_device = 28,
        no_stream_resources = 63,
        no_such_device_or_address = 6,
        no_such_device = 19,
        no_such_file_or_directory = 2,
        no_such_process = 3,
        not_a_directory = 20,
        not_a_socket = 88,
        not_a_stream = 60,
        not_connected = 107,
        not_enough_memory = 12,
        not_supported = 95,
        operation_canceled = 125,
        operation_in_progress = 115,
        operation_not_permitted = 1,
        operation_not_supported = 95,
        operation_would_block = 11,
        owner_dead = 130,
        permission_denied = 13,
        protocol_error = 71,
        protocol_not_supported = 93,
        read_only_file_system = 30,
        resource_deadlock_would_occur = 35,
        resource_unavailable_try_again = 11,
        result_out_of_range = 34,
        state_not_recoverable = 131,
        stream_timeout = 62,
        text_file_busy = 26,
        timed_out = 110,
        too_many_files_open_in_system = 23,
        too_many_files_open = 24,
        too_many_links = 31,
        too_many_symbolic_link_levels = 40,
        value_too_large = 75,
        wrong_protocol_type = 91
    };

    template <class t>
    struct is_error_code_enum : false_type
    {
    };

    template <class t>
    inline constexpr bool is_error_code_enum_v = is_error_code_enum<t>::value;

    template <class t>
    struct is_error_condition_enum : false_type
    {
    };

    template <>
    struct is_error_condition_enum<errc> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_error_condition_enum_v = is_error_condition_enum<t>::value;

    class error_message
    {
      public:

        constexpr error_message() noexcept = default;

        constexpr error_message(char const* s) noexcept
            : ptr_(s != nullptr ? s : "")
            , len_(luna::ex_detail::cstr_len_const(ptr_))
        {
        }

        [[nodiscard]] constexpr operator char const*() const noexcept
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto c_str() const noexcept -> char const*
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto data() const noexcept -> char const*
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto size() const noexcept -> size_t
        {
            return len_;
        }

        [[nodiscard]] constexpr auto empty() const noexcept -> bool
        {
            return len_ == 0;
        }

        [[nodiscard]] constexpr auto operator==(error_message const& rhs) const noexcept -> bool
        {
            if (len_ != rhs.len_)
            {
                return false;
            }
            for (size_t i = 0; i < len_; ++i)
            {
                if (ptr_[i] != rhs.ptr_[i])
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] constexpr auto operator==(char const* rhs) const noexcept -> bool
        {
            return *this == error_message(rhs);
        }

      private:

        char const* ptr_ = "";
        size_t len_ = 0;
    };
}

export namespace std
{
    class error_category;

    [[nodiscard]] inline auto generic_category() noexcept -> error_category const&;
    [[nodiscard]] inline auto system_category() noexcept -> error_category const&;
    class error_condition;
    class error_code;
    [[nodiscard]] inline auto make_error_condition(errc e) noexcept -> error_condition;
    [[nodiscard]] inline auto make_error_code(errc e) noexcept -> error_code;

    class error_condition
    {
      public:

        constexpr error_condition() noexcept
            : val_(0)
            , cat_(&generic_category())
        {
        }

        constexpr error_condition(int val, error_category const& cat) noexcept
            : val_(val)
            , cat_(&cat)
        {
        }

        template <class enum_t>
            requires is_error_condition_enum_v<enum_t>
        constexpr error_condition(enum_t e) noexcept
            : error_condition(make_error_condition(e))
        {
        }

        constexpr auto assign(int val, error_category const& cat) noexcept -> void
        {
            val_ = val;
            cat_ = &cat;
        }

        constexpr auto clear() noexcept -> void
        {
            val_ = 0;
            cat_ = &generic_category();
        }

        [[nodiscard]] constexpr auto value() const noexcept -> int
        {
            return val_;
        }

        [[nodiscard]] constexpr auto category() const noexcept -> error_category const&
        {
            return *cat_;
        }

        template <class dummy = void>
        [[nodiscard]] auto message() const -> error_message
        {
            return cat_->message(val_);
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return val_ != 0;
        }

        [[nodiscard]] constexpr auto operator==(error_condition const& rhs) const noexcept -> bool
        {
            return cat_ == rhs.cat_ && val_ == rhs.val_;
        }

        [[nodiscard]] constexpr auto operator<=>(error_condition const& rhs) const noexcept -> strong_ordering
        {
            if (cat_ < rhs.cat_)
            {
                return strong_ordering::less;
            }
            if (cat_ > rhs.cat_)
            {
                return strong_ordering::greater;
            }
            if (val_ < rhs.val_)
            {
                return strong_ordering::less;
            }
            if (val_ > rhs.val_)
            {
                return strong_ordering::greater;
            }
            return strong_ordering::equal;
        }

      private:

        int val_ = 0;
        error_category const* cat_ = nullptr;
    };

    class error_code
    {
      public:

        constexpr error_code() noexcept
            : val_(0)
            , cat_(&system_category())
        {
        }

        constexpr error_code(int val, error_category const& cat) noexcept
            : val_(val)
            , cat_(&cat)
        {
        }

        template <class enum_t>
            requires is_error_code_enum_v<enum_t>
        constexpr error_code(enum_t e) noexcept
            : error_code(make_error_code(e))
        {
        }

        constexpr error_code(errc e) noexcept
            : val_(static_cast<int>(e))
            , cat_(&generic_category())
        {
        }

        constexpr auto assign(int val, error_category const& cat) noexcept -> void
        {
            val_ = val;
            cat_ = &cat;
        }

        constexpr auto clear() noexcept -> void
        {
            val_ = 0;
            cat_ = &system_category();
        }

        [[nodiscard]] constexpr auto value() const noexcept -> int
        {
            return val_;
        }

        [[nodiscard]] constexpr auto category() const noexcept -> error_category const&
        {
            return *cat_;
        }

        template <class dummy = void>
        [[nodiscard]] auto default_error_condition() const noexcept -> error_condition
        {
            return cat_->default_error_condition(val_);
        }

        template <class dummy = void>
        [[nodiscard]] auto message() const -> error_message
        {
            return cat_->message(val_);
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return val_ != 0;
        }

        [[nodiscard]] constexpr auto operator==(error_code const& rhs) const noexcept -> bool
        {
            return cat_ == rhs.cat_ && val_ == rhs.val_;
        }

        [[nodiscard]] constexpr auto operator<=>(error_code const& rhs) const noexcept -> strong_ordering
        {
            if (cat_ < rhs.cat_)
            {
                return strong_ordering::less;
            }
            if (cat_ > rhs.cat_)
            {
                return strong_ordering::greater;
            }
            if (val_ < rhs.val_)
            {
                return strong_ordering::less;
            }
            if (val_ > rhs.val_)
            {
                return strong_ordering::greater;
            }
            return strong_ordering::equal;
        }

      private:

        int val_ = 0;
        error_category const* cat_ = nullptr;
    };

    class error_category
    {
      public:

        constexpr error_category() noexcept = default;
        error_category(error_category const&) = delete;
        auto operator=(error_category const&) -> error_category& = delete;
        constexpr virtual ~error_category() noexcept = default;

        virtual char const* name() const noexcept = 0;

        [[nodiscard]] virtual auto default_error_condition(int ev) const noexcept -> error_condition
        {
            return error_condition(ev, *this);
        }

        [[nodiscard]] virtual auto equivalent(int code, error_condition const& cond) const noexcept -> bool
        {
            return default_error_condition(code) == cond;
        }

        [[nodiscard]] virtual auto equivalent(error_code const& code, int cond) const noexcept -> bool
        {
            return *this == code.category() && code.value() == cond;
        }

        [[nodiscard]] virtual auto message(int ev) const -> error_message
        {
            return ev == 0 ? error_message("success") : error_message("error");
        }

        [[nodiscard]] auto operator==(error_category const& rhs) const noexcept -> bool
        {
            return this == &rhs;
        }

        [[nodiscard]] auto operator<=>(error_category const& rhs) const noexcept -> strong_ordering
        {
            if (this == &rhs)
            {
                return strong_ordering::equal;
            }
            return this < &rhs ? strong_ordering::less : strong_ordering::greater;
        }
    };

    namespace ex_cats
    {
        class generic_cat final : public error_category
        {
          public:

            constexpr generic_cat() noexcept = default;

            [[nodiscard]] auto name() const noexcept -> char const* override
            {
                return "generic";
            }
        };

        class system_cat final : public error_category
        {
          public:

            constexpr system_cat() noexcept = default;

            [[nodiscard]] auto name() const noexcept -> char const* override
            {
                return "system";
            }
        };

        inline constexpr generic_cat generic_instance = generic_cat();
        inline constexpr system_cat system_instance = system_cat();
    }

    [[nodiscard]] inline auto generic_category() noexcept -> error_category const&
    {
        return ex_cats::generic_instance;
    }

    [[nodiscard]] inline auto system_category() noexcept -> error_category const&
    {
        return ex_cats::system_instance;
    }

    [[nodiscard]] inline auto make_error_condition(errc e) noexcept -> error_condition
    {
        return error_condition(static_cast<int>(e), generic_category());
    }

    [[nodiscard]] inline auto make_error_code(errc e) noexcept -> error_code
    {
        return error_code(static_cast<int>(e), generic_category());
    }

    [[nodiscard]] inline auto operator==(error_code const& lhs, error_condition const& rhs) noexcept -> bool
    {
        return lhs.category().equivalent(lhs.value(), rhs)
            || rhs.category().equivalent(lhs, rhs.value());
    }

    class system_error : public runtime_error
    {
      public:

        explicit system_error(error_code ec, char const* what_arg = "std::system_error") noexcept
            : runtime_error(what_arg)
            , code_(ec)
        {
        }

        system_error(int ev, error_category const& ecat, char const* what_arg = "std::system_error") noexcept
            : runtime_error(what_arg)
            , code_(ev, ecat)
        {
        }

        [[nodiscard]] auto code() const noexcept -> error_code const&
        {
            return code_;
        }

      private:

        error_code code_;
    };

    class stacktrace_entry
    {
      public:

        using native_handle_type = void const*;

        constexpr stacktrace_entry() noexcept = default;

        constexpr explicit stacktrace_entry(native_handle_type addr) noexcept
            : addr_(addr)
        {
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return addr_ != nullptr;
        }

        [[nodiscard]] constexpr auto native_handle() const noexcept -> native_handle_type
        {
            return addr_;
        }

        [[nodiscard]] constexpr auto operator==(stacktrace_entry const& rhs) const noexcept -> bool = default;

        [[nodiscard]] auto operator<=>(stacktrace_entry const& rhs) const noexcept -> strong_ordering
        {
            auto a = reinterpret_cast<uintptr_t>(addr_);
            auto b = reinterpret_cast<uintptr_t>(rhs.addr_);
            if (a < b)
            {
                return strong_ordering::less;
            }
            if (a > b)
            {
                return strong_ordering::greater;
            }
            return strong_ordering::equal;
        }

      private:

        native_handle_type addr_ = nullptr;
    };

    template <class alloc_t = void>
    class basic_stacktrace
    {
      public:

        using value_type = stacktrace_entry;
        using const_iterator = value_type const*;
        using iterator = const_iterator;
        using size_type = size_t;
        using difference_type = ptrdiff_t;

        basic_stacktrace() noexcept = default;

        basic_stacktrace(basic_stacktrace const& other) noexcept
        {
            copy_from(other);
        }

        basic_stacktrace(basic_stacktrace&& other) noexcept
            : data_(other.data_)
            , size_(other.size_)
        {
            other.data_ = nullptr;
            other.size_ = 0;
        }

        auto operator=(basic_stacktrace const& other) noexcept -> basic_stacktrace&
        {
            if (this != &other)
            {
                clear();
                copy_from(other);
            }
            return *this;
        }

        auto operator=(basic_stacktrace&& other) noexcept -> basic_stacktrace&
        {
            if (this != &other)
            {
                clear();
                data_ = other.data_;
                size_ = other.size_;
                other.data_ = nullptr;
                other.size_ = 0;
            }
            return *this;
        }

        ~basic_stacktrace() noexcept
        {
            clear();
        }

        [[nodiscard]] static auto current(size_type skip = 0, size_type max_depth = 64) noexcept -> basic_stacktrace
        {
            basic_stacktrace out;
            if (max_depth == 0)
            {
                return out;
            }
            size_type cap = max_depth > 256 ? 256 : max_depth;
            void* raw[256];
            for (size_type i = 0; i < cap; ++i)
            {
                raw[i] = nullptr;
            }
            luna::pal::u32 captured = luna::pal::capture_stacktrace(
                raw,
                static_cast<luna::pal::u32>(cap),
                static_cast<luna::pal::u32>(skip + 1)
            );
            if (captured == 0u)
            {
                return out;
            }
            void* mem = luna::pal::heap_alloc(sizeof(value_type) * captured, alignof(value_type));
            if (mem == nullptr)
            {
                return out;
            }
            out.data_ = static_cast<value_type*>(mem);
            out.size_ = captured;
            for (size_type i = 0; i < out.size_; ++i)
            {
                out.data_[i] = stacktrace_entry(raw[i]);
            }
            return out;
        }

        [[nodiscard]] auto empty() const noexcept -> bool
        {
            return size_ == 0;
        }

        [[nodiscard]] auto size() const noexcept -> size_type
        {
            return size_;
        }

        [[nodiscard]] auto begin() const noexcept -> const_iterator
        {
            return data_;
        }

        [[nodiscard]] auto end() const noexcept -> const_iterator
        {
            return data_ + size_;
        }

        [[nodiscard]] auto operator[](size_type pos) const noexcept -> value_type const&
        {
            return data_[pos];
        }

      private:

        auto clear() noexcept -> void
        {
            if (data_ != nullptr)
            {
                luna::pal::heap_free(data_, alignof(value_type));
                data_ = nullptr;
            }
            size_ = 0;
        }

        auto copy_from(basic_stacktrace const& other) noexcept -> void
        {
            if (other.size_ == 0 || other.data_ == nullptr)
            {
                return;
            }
            void* mem = luna::pal::heap_alloc(sizeof(value_type) * other.size_, alignof(value_type));
            if (mem == nullptr)
            {
                return;
            }
            data_ = static_cast<value_type*>(mem);
            size_ = other.size_;
            for (size_type i = 0; i < size_; ++i)
            {
                data_[i] = other.data_[i];
            }
        }

        value_type* data_ = nullptr;
        size_type size_ = 0;
    };

    using stacktrace = basic_stacktrace<void>;
}

export
{
    [[nodiscard]] inline auto operator new(std::size_t size, std::nothrow_t const&) noexcept -> void*
    {
        std::size_t bytes = size == 0 ? 1 : size;
        for (;;)
        {
            void* p = luna::pal::heap_alloc(bytes, 16u);
            if (p != nullptr)
            {
                return p;
            }
            std::new_handler h = std::get_new_handler();
            if (h == nullptr)
            {
                return nullptr;
            }
            h();
        }
    }

    [[nodiscard]] inline auto operator new(std::size_t size) -> void*
    {
        void* p = ::operator new(size, std::nothrow);
        if (p == nullptr)
        {
            std::throw_exception(std::bad_alloc());
        }
        return p;
    }

    [[nodiscard]] inline auto operator new[](std::size_t size, std::nothrow_t const&) noexcept -> void*
    {
        return ::operator new(size, std::nothrow);
    }

    [[nodiscard]] inline auto operator new[](std::size_t size) -> void*
    {
        return ::operator new(size);
    }

    [[nodiscard]] inline auto operator new(
        std::size_t size,
        std::align_val_t al,
        std::nothrow_t const&
    ) noexcept -> void*
    {
        std::size_t a = static_cast<std::size_t>(al);
        if (a < 16u)
        {
            a = 16u;
        }
        std::size_t bytes = size == 0 ? 1 : size;
        for (;;)
        {
            void* p = luna::pal::heap_alloc(bytes, a);
            if (p != nullptr)
            {
                return p;
            }
            std::new_handler h = std::get_new_handler();
            if (h == nullptr)
            {
                return nullptr;
            }
            h();
        }
    }

    [[nodiscard]] inline auto operator new(std::size_t size, std::align_val_t al) -> void*
    {
        void* p = ::operator new(size, al, std::nothrow);
        if (p == nullptr)
        {
            std::throw_exception(std::bad_alloc());
        }
        return p;
    }

    [[nodiscard]] inline auto operator new[](
        std::size_t size,
        std::align_val_t al,
        std::nothrow_t const&
    ) noexcept -> void*
    {
        return ::operator new(size, al, std::nothrow);
    }

    [[nodiscard]] inline auto operator new[](std::size_t size, std::align_val_t al) -> void*
    {
        return ::operator new(size, al);
    }

    inline auto operator delete(void* ptr) noexcept -> void
    {
        if (ptr != nullptr)
        {
            luna::pal::heap_free(ptr, 16u);
        }
    }

    inline auto operator delete[](void* ptr) noexcept -> void
    {
        ::operator delete(ptr);
    }

    inline auto operator delete(void* ptr, std::size_t) noexcept -> void
    {
        ::operator delete(ptr);
    }

    inline auto operator delete[](void* ptr, std::size_t) noexcept -> void
    {
        ::operator delete(ptr);
    }

    inline auto operator delete(void* ptr, std::nothrow_t const&) noexcept -> void
    {
        ::operator delete(ptr);
    }

    inline auto operator delete[](void* ptr, std::nothrow_t const&) noexcept -> void
    {
        ::operator delete(ptr);
    }

    inline auto operator delete(void* ptr, std::align_val_t al) noexcept -> void
    {
        if (ptr != nullptr)
        {
            std::size_t a = static_cast<std::size_t>(al);
            luna::pal::heap_free(ptr, a < 16u ? 16u : a);
        }
    }

    inline auto operator delete[](void* ptr, std::align_val_t al) noexcept -> void
    {
        ::operator delete(ptr, al);
    }

    inline auto operator delete(void* ptr, std::size_t, std::align_val_t al) noexcept -> void
    {
        ::operator delete(ptr, al);
    }

    inline auto operator delete[](void* ptr, std::size_t, std::align_val_t al) noexcept -> void
    {
        ::operator delete(ptr, al);
    }

    inline auto operator delete(void* ptr, std::align_val_t al, std::nothrow_t const&) noexcept -> void
    {
        ::operator delete(ptr, al);
    }

    inline auto operator delete[](void* ptr, std::align_val_t al, std::nothrow_t const&) noexcept -> void
    {
        ::operator delete(ptr, al);
    }
}

export namespace luna
{
    using std::align_val_t;
    using std::bad_alloc;
    using std::bad_array_new_length;
    using std::bad_cast;
    using std::bad_exception;
    using std::bad_typeid;
    using std::basic_stacktrace;
    using std::current_exception;
    using std::domain_error;
    using std::errc;
    using std::error_category;
    using std::error_code;
    using std::error_condition;
    using std::exception;
    using std::exception_ptr;
    using std::generic_category;
    using std::get_new_handler;
    using std::get_terminate;
    using std::invalid_argument;
    using std::launder;
    using std::length_error;
    using std::logic_error;
    using std::make_error_code;
    using std::make_error_condition;
    using std::make_exception_ptr;
    using std::nested_exception;
    using std::new_handler;
    using std::nothrow;
    using std::nothrow_t;
    using std::out_of_range;
    using std::overflow_error;
    using std::range_error;
    using std::rethrow_exception;
    using std::rethrow_if_nested;
    using std::runtime_error;
    using std::set_new_handler;
    using std::set_terminate;
    using std::stacktrace;
    using std::stacktrace_entry;
    using std::system_category;
    using std::system_error;
    using std::terminate;
    using std::terminate_handler;
    using std::throw_exception;
    using std::throw_with_nested;
    using std::type_index;
    using std::type_info;
    using std::uncaught_exceptions;
    using std::underflow_error;
}

static_assert(sizeof(std::type_info) == 16 && alignof(std::type_info) == 8);
static_assert(sizeof(std::exception_ptr) == 8 && alignof(std::exception_ptr) == 8);
