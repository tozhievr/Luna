/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.coroutine;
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
import std.concurrency;

namespace luna::coro_detail
{
    inline void noop_frame_fn(void*) noexcept
    {
    }

    struct noop_frame_layout
    {
        void (*resume_fn)(void*) noexcept = &noop_frame_fn;
        void (*destroy_fn)(void*) noexcept = &noop_frame_fn;
    };

    inline noop_frame_layout g_noop_frame = noop_frame_layout();
}

export namespace std
{
    // === <coroutine> ===

    template <typename r_t, typename... args_t>
    struct coroutine_traits
    {
    };

    template <typename r_t, typename... args_t>
        requires requires
        {
            typename r_t::promise_type;
        }
    struct coroutine_traits<r_t, args_t...>
    {
        using promise_type = typename r_t::promise_type;
    };

    template <typename promise_t>
    class coroutine_handle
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

        [[nodiscard]] constexpr operator coroutine_handle<void>() const noexcept
        {
            return coroutine_handle<void>::from_address(addr_);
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

        [[nodiscard]] auto promise() const noexcept -> promise_t&
        {
            char* base = static_cast<char*>(addr_);
            return *reinterpret_cast<promise_t*>(base + sizeof(luna::coro_detail::noop_frame_layout));
        }

        [[nodiscard]] static auto from_promise(promise_t& p) noexcept -> coroutine_handle
        {
            char* pbytes = reinterpret_cast<char*>(addressof(p));
            return from_address(pbytes - sizeof(luna::coro_detail::noop_frame_layout));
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

    struct noop_coroutine_promise
    {
    };

    template <>
    class coroutine_handle<noop_coroutine_promise>
    {
      public:

        [[nodiscard]] constexpr operator coroutine_handle<void>() const noexcept
        {
            return coroutine_handle<void>::from_address(addr_);
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return true;
        }

        [[nodiscard]] constexpr auto done() const noexcept -> bool
        {
            return false;
        }

        constexpr void operator()() const noexcept
        {
        }

        constexpr void resume() const noexcept
        {
        }

        constexpr void destroy() const noexcept
        {
        }

        [[nodiscard]] auto promise() const noexcept -> noop_coroutine_promise&
        {
            static noop_coroutine_promise p;
            return p;
        }

        [[nodiscard]] constexpr auto address() const noexcept -> void*
        {
            return addr_;
        }

      private:

        friend auto noop_coroutine() noexcept -> coroutine_handle<noop_coroutine_promise>;

        constexpr explicit coroutine_handle(void* addr) noexcept
            : addr_(addr)
        {
        }

        void* addr_ = nullptr;
    };

    using noop_coroutine_handle = coroutine_handle<noop_coroutine_promise>;

    [[nodiscard]] inline auto noop_coroutine() noexcept -> noop_coroutine_handle
    {
        return noop_coroutine_handle(static_cast<void*>(&luna::coro_detail::g_noop_frame));
    }

    struct suspend_never
    {
        [[nodiscard]] constexpr auto await_ready() const noexcept -> bool
        {
            return true;
        }

        constexpr void await_suspend(coroutine_handle<>) const noexcept
        {
        }

        constexpr void await_resume() const noexcept
        {
        }
    };

    struct suspend_always
    {
        [[nodiscard]] constexpr auto await_ready() const noexcept -> bool
        {
            return false;
        }

        constexpr void await_suspend(coroutine_handle<>) const noexcept
        {
        }

        constexpr void await_resume() const noexcept
        {
        }
    };
}

export namespace std::execution
{
    // === Execution Policies (used by <algorithm> and <numeric>) ===

    struct sequenced_policy
    {
    };

    struct parallel_policy
    {
    };

    struct parallel_unsequenced_policy
    {
    };

    struct unsequenced_policy
    {
    };

    inline constexpr sequenced_policy seq = sequenced_policy();
    inline constexpr parallel_policy par = parallel_policy();
    inline constexpr parallel_unsequenced_policy par_unseq = parallel_unsequenced_policy();
    inline constexpr unsequenced_policy unseq = unsequenced_policy();

    template <typename t>
    struct is_execution_policy : false_type
    {
    };

    template <>
    struct is_execution_policy<sequenced_policy> : true_type
    {
    };

    template <>
    struct is_execution_policy<parallel_policy> : true_type
    {
    };

    template <>
    struct is_execution_policy<parallel_unsequenced_policy> : true_type
    {
    };

    template <>
    struct is_execution_policy<unsequenced_policy> : true_type
    {
    };

    template <typename t>
    inline constexpr bool is_execution_policy_v = is_execution_policy<remove_cvref_t<t>>::value;

    // === P2300 Tags, Environments, Queries & Concepts ===

    struct receiver_t
    {
    };

    struct operation_state_t
    {
    };

    struct sender_t
    {
    };

    struct scheduler_t
    {
    };

    struct empty_env
    {
    };

    template <typename... envs_t>
    struct env : envs_t...
    {
        using envs_t::query...;
    };

    template <typename... envs_t>
    env(envs_t...) -> env<envs_t...>;

    struct get_env_t
    {
        template <typename t>
        [[nodiscard]] constexpr auto operator()(t const& obj) const noexcept
        {
            if constexpr (requires
            {
                obj.get_env();
            })
            {
                return obj.get_env();
            }
            else
            {
                return empty_env();
            }
        }
    };

    inline constexpr get_env_t get_env = get_env_t();

    template <typename t>
    using env_of_t = decltype(get_env(declval<t>()));

    struct get_scheduler_t
    {
        template <typename e_t>
            requires requires(e_t const& e, get_scheduler_t const& q)
            {
                e.query(q);
            }
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            return e.query(*this);
        }
    };

    inline constexpr get_scheduler_t get_scheduler = get_scheduler_t();

    struct get_delegation_scheduler_t
    {
        template <typename e_t>
            requires requires(e_t const& e, get_delegation_scheduler_t const& q)
            {
                e.query(q);
            }
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            return e.query(*this);
        }
    };

    inline constexpr get_delegation_scheduler_t get_delegation_scheduler = get_delegation_scheduler_t();

    struct never_stop_token
    {
        struct callback_type
        {
            template <typename fn_t>
            constexpr explicit callback_type(never_stop_token, fn_t&&) noexcept
            {
            }
        };

        [[nodiscard]] static constexpr auto stop_requested() noexcept -> bool
        {
            return false;
        }

        [[nodiscard]] static constexpr auto stop_possible() noexcept -> bool
        {
            return false;
        }

        [[nodiscard]] friend constexpr auto operator==(
            never_stop_token,
            never_stop_token
        ) noexcept -> bool = default;
    };

    struct get_stop_token_t
    {
        template <typename e_t>
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            if constexpr (requires
            {
                e.query(*this);
            })
            {
                return e.query(*this);
            }
            else
            {
                return never_stop_token();
            }
        }
    };

    inline constexpr get_stop_token_t get_stop_token = get_stop_token_t();

    template <typename t>
    using stop_token_of_t = remove_cvref_t<decltype(get_stop_token(declval<t>()))>;

    struct get_allocator_t
    {
        template <typename e_t>
            requires requires(e_t const& e, get_allocator_t const& q)
            {
                e.query(q);
            }
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            return e.query(*this);
        }
    };

    inline constexpr get_allocator_t get_allocator = get_allocator_t();

    struct default_domain
    {
    };

    struct get_domain_t
    {
        template <typename e_t>
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            if constexpr (requires
            {
                e.query(*this);
            })
            {
                return e.query(*this);
            }
            else
            {
                return default_domain();
            }
        }
    };

    inline constexpr get_domain_t get_domain = get_domain_t();

    template <typename tag_t>
    struct get_completion_scheduler_t
    {
        template <typename e_t>
            requires requires(e_t const& e, get_completion_scheduler_t const& q)
            {
                e.query(q);
            }
        [[nodiscard]] constexpr auto operator()(e_t const& e) const noexcept
        {
            return e.query(*this);
        }
    };

    template <typename tag_t>
    inline constexpr get_completion_scheduler_t<tag_t> get_completion_scheduler =
        get_completion_scheduler_t<tag_t>();

    // === CPOs (set_value, set_error, set_stopped, connect, start, schedule) ===

    struct set_value_t
    {
        template <typename r_t, typename... args_t>
        constexpr void operator()(r_t&& r, args_t&&... args) const noexcept
        {
            forward<r_t>(r).set_value(forward<args_t>(args)...);
        }
    };

    inline constexpr set_value_t set_value = set_value_t();

    struct set_error_t
    {
        template <typename r_t, typename e_t>
        constexpr void operator()(r_t&& r, e_t&& err) const noexcept
        {
            forward<r_t>(r).set_error(forward<e_t>(err));
        }
    };

    inline constexpr set_error_t set_error = set_error_t();

    struct set_stopped_t
    {
        template <typename r_t>
        constexpr void operator()(r_t&& r) const noexcept
        {
            forward<r_t>(r).set_stopped();
        }
    };

    inline constexpr set_stopped_t set_stopped = set_stopped_t();

    template <typename... sigs_t>
    struct completion_signatures
    {
    };

    template <typename r_t>
    concept receiver = requires
    {
        typename remove_cvref_t<r_t>::receiver_concept;
    } && same_as<typename remove_cvref_t<r_t>::receiver_concept, receiver_t>;

    template <typename op_t>
    concept operation_state = requires(op_t& op)
    {
        {
            op.start()
        } noexcept;
    };

    template <typename s_t>
    concept sender = requires
    {
        typename remove_cvref_t<s_t>::sender_concept;
    } && same_as<typename remove_cvref_t<s_t>::sender_concept, sender_t>;

    template <typename s_t, typename e_t = empty_env>
    concept sender_in = sender<s_t>;

    struct connect_t
    {
        template <sender s_t, receiver r_t>
        constexpr auto operator()(s_t&& s, r_t&& r) const
        {
            return forward<s_t>(s).connect(forward<r_t>(r));
        }
    };

    inline constexpr connect_t connect = connect_t();

    struct start_t
    {
        template <operation_state op_t>
        constexpr void operator()(op_t& op) const noexcept
        {
            op.start();
        }
    };

    inline constexpr start_t start = start_t();

    struct schedule_t
    {
        template <typename sch_t>
        [[nodiscard]] constexpr auto operator()(sch_t&& sch) const noexcept
        {
            return forward<sch_t>(sch).schedule();
        }
    };

    inline constexpr schedule_t schedule = schedule_t();

    template <typename sch_t>
    concept scheduler = requires(sch_t const& sch)
    {
        typename remove_cvref_t<sch_t>::scheduler_concept;
        {
            sch.schedule()
        } -> sender;
    };

    template <typename s_t, typename r_t>
    using connect_result_t = decltype(connect(declval<s_t>(), declval<r_t>()));

    // === Sender Pipe Support ===

    template <typename derived_t>
    struct sender_adaptor_closure
    {
    };

    template <sender s_t, typename closure_t>
        requires is_base_of_v<sender_adaptor_closure<remove_cvref_t<closure_t>>, remove_cvref_t<closure_t>>
    [[nodiscard]] constexpr auto operator|(s_t&& s, closure_t&& c)
    {
        return forward<closure_t>(c)(forward<s_t>(s));
    }

    // === just / just_error / just_stopped ===

    template <typename... ts>
    struct just_sender
    {
        using sender_concept = sender_t;
        using value_tuple = tuple<ts...>;
        using completion_signatures = execution::completion_signatures<set_value_t(ts...)>;

        tuple<ts...> values;

        template <receiver r_t>
        struct op_state
        {
            using operation_state_concept = operation_state_t;

            tuple<ts...> values;
            r_t recv;

            void start() noexcept
            {
                apply([this](ts&... vs) noexcept
                {
                    execution::set_value(move(recv), move(vs)...);
                }, values);
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return op_state<r_t>(values, move(recv));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return op_state<r_t>(move(values), move(recv));
        }
    };

    template <typename... ts>
    [[nodiscard]] constexpr auto just(ts&&... vals) -> just_sender<decay_t<ts>...>
    {
        return just_sender<decay_t<ts>...>(tuple<decay_t<ts>...>(forward<ts>(vals)...));
    }

    template <typename e_t>
    struct just_error_sender
    {
        using sender_concept = sender_t;
        using completion_signatures = execution::completion_signatures<set_error_t(e_t)>;

        e_t err;

        template <receiver r_t>
        struct op_state
        {
            using operation_state_concept = operation_state_t;

            e_t err;
            r_t recv;

            void start() noexcept
            {
                execution::set_error(move(recv), move(err));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return op_state<r_t>(err, move(recv));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return op_state<r_t>(move(err), move(recv));
        }
    };

    template <typename e_t>
    [[nodiscard]] constexpr auto just_error(e_t&& err) -> just_error_sender<decay_t<e_t>>
    {
        return just_error_sender<decay_t<e_t>>(forward<e_t>(err));
    }

    struct just_stopped_sender
    {
        using sender_concept = sender_t;
        using completion_signatures = execution::completion_signatures<set_stopped_t()>;

        template <receiver r_t>
        struct op_state
        {
            using operation_state_concept = operation_state_t;

            r_t recv;

            void start() noexcept
            {
                execution::set_stopped(move(recv));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const noexcept
        {
            return op_state<r_t>(move(recv));
        }
    };

    [[nodiscard]] constexpr auto just_stopped() noexcept -> just_stopped_sender
    {
        return just_stopped_sender();
    }

    // === inline_scheduler ===

    struct inline_scheduler
    {
        using scheduler_concept = scheduler_t;

        struct env
        {
            [[nodiscard]] constexpr auto query(get_completion_scheduler_t<set_value_t>) const noexcept
                -> inline_scheduler
            {
                return inline_scheduler();
            }
        };

        struct schedule_sender
        {
            using sender_concept = sender_t;
            using value_tuple = tuple<>;
            using completion_signatures = execution::completion_signatures<set_value_t()>;

            template <receiver r_t>
            struct op_state
            {
                using operation_state_concept = operation_state_t;

                r_t recv;

                void start() noexcept
                {
                    execution::set_value(move(recv));
                }
            };

            [[nodiscard]] constexpr auto get_env() const noexcept -> env
            {
                return env();
            }

            template <receiver r_t>
            auto connect(r_t recv) const noexcept
            {
                return op_state<r_t>(move(recv));
            }
        };

        [[nodiscard]] constexpr auto schedule() const noexcept -> schedule_sender
        {
            return schedule_sender();
        }

        [[nodiscard]] friend constexpr auto operator==(
            inline_scheduler const&,
            inline_scheduler const&
        ) noexcept -> bool = default;
    };

    // === then / upon_error / upon_stopped ===

    namespace detail
    {
        template <typename t>
        struct wrap_value_tuple
        {
            using type = tuple<decay_t<t>>;
        };

        template <>
        struct wrap_value_tuple<void>
        {
            using type = tuple<>;
        };

        template <typename s_t, typename fn_t>
        struct then_value_tuple
        {
            using up_tuple = typename remove_cvref_t<s_t>::value_tuple;

            static auto deduce()
            {
                return apply([](auto&&... xs)
                {
                    return declval<fn_t&>()(forward<decltype(xs)>(xs)...);
                }, declval<up_tuple>());
            }

            using raw_res_t = decltype(deduce());
            using type = typename wrap_value_tuple<raw_res_t>::type;
        };
    }

    template <sender s_t, typename fn_t>
    struct then_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename detail::then_value_tuple<s_t, fn_t>::type;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct then_receiver
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            [[nodiscard]] auto get_env() const noexcept
            {
                return execution::get_env(downstream);
            }

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                try
                {
                    using result_t = decltype(invoke(move(fn), forward<args_t>(args)...));
                    if constexpr (is_void_v<result_t>)
                    {
                        invoke(move(fn), forward<args_t>(args)...);
                        execution::set_value(move(downstream));
                    }
                    else
                    {
                        execution::set_value(move(downstream), invoke(move(fn), forward<args_t>(args)...));
                    }
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return execution::connect(upstream, then_receiver<r_t>(fn, move(recv)));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), then_receiver<r_t>(move(fn), move(recv)));
        }
    };

    template <typename fn_t>
    struct then_closure : sender_adaptor_closure<then_closure<fn_t>>
    {
        fn_t fn;

        template <sender s_t>
        auto operator()(s_t&& s) const&
        {
            return then_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), fn);
        }

        template <sender s_t>
        auto operator()(s_t&& s) &&
        {
            return then_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto then(s_t&& s, fn_t fn)
    {
        return then_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    template <typename fn_t>
    [[nodiscard]] constexpr auto then(fn_t fn)
    {
        return then_closure<fn_t>(sender_adaptor_closure<then_closure<fn_t>>(), move(fn));
    }

    template <sender s_t, typename fn_t>
    struct upon_error_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct recv_t
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            [[nodiscard]] auto get_env() const noexcept
            {
                return execution::get_env(downstream);
            }

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                execution::set_value(move(downstream), forward<args_t>(args)...);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                try
                {
                    using result_t = decltype(invoke(move(fn), forward<e_t>(e)));
                    if constexpr (is_void_v<result_t>)
                    {
                        invoke(move(fn), forward<e_t>(e));
                        execution::set_value(move(downstream));
                    }
                    else
                    {
                        execution::set_value(move(downstream), invoke(move(fn), forward<e_t>(e)));
                    }
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return execution::connect(upstream, recv_t<r_t>(fn, move(recv)));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), recv_t<r_t>(move(fn), move(recv)));
        }
    };

    template <typename fn_t>
    struct upon_error_closure : sender_adaptor_closure<upon_error_closure<fn_t>>
    {
        fn_t fn;

        template <sender s_t>
        auto operator()(s_t&& s) &&
        {
            return upon_error_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto upon_error(s_t&& s, fn_t fn)
    {
        return upon_error_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    template <typename fn_t>
    [[nodiscard]] constexpr auto upon_error(fn_t fn)
    {
        return upon_error_closure<fn_t>(sender_adaptor_closure<upon_error_closure<fn_t>>(), move(fn));
    }

    template <sender s_t, typename fn_t>
    struct upon_stopped_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct recv_t
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            [[nodiscard]] auto get_env() const noexcept
            {
                return execution::get_env(downstream);
            }

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                execution::set_value(move(downstream), forward<args_t>(args)...);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                try
                {
                    using result_t = decltype(invoke(move(fn)));
                    if constexpr (is_void_v<result_t>)
                    {
                        invoke(move(fn));
                        execution::set_value(move(downstream));
                    }
                    else
                    {
                        execution::set_value(move(downstream), invoke(move(fn)));
                    }
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return execution::connect(upstream, recv_t<r_t>(fn, move(recv)));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), recv_t<r_t>(move(fn), move(recv)));
        }
    };

    template <typename fn_t>
    struct upon_stopped_closure : sender_adaptor_closure<upon_stopped_closure<fn_t>>
    {
        fn_t fn;

        template <sender s_t>
        auto operator()(s_t&& s) &&
        {
            return upon_stopped_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto upon_stopped(s_t&& s, fn_t fn)
    {
        return upon_stopped_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    template <typename fn_t>
    [[nodiscard]] constexpr auto upon_stopped(fn_t fn)
    {
        return upon_stopped_closure<fn_t>(sender_adaptor_closure<upon_stopped_closure<fn_t>>(), move(fn));
    }

    // === let_value / let_error / let_stopped ===

    namespace detail
    {
        template <typename s_t, typename fn_t>
        struct let_value_tuple
        {
            using up_tuple = typename remove_cvref_t<s_t>::value_tuple;

            static auto deduce_sender()
            {
                return apply([](auto&&... xs)
                {
                    return declval<fn_t&>()(forward<decltype(xs)>(xs)...);
                }, declval<up_tuple>());
            }

            using next_sender_t = remove_cvref_t<decltype(deduce_sender())>;
            using type = typename next_sender_t::value_tuple;
        };
    }

    template <sender s_t, typename fn_t>
    struct let_value_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename detail::let_value_tuple<s_t, fn_t>::type;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct let_recv
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            [[nodiscard]] auto get_env() const noexcept
            {
                return execution::get_env(downstream);
            }

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                try
                {
                    auto next_s = invoke(move(fn), forward<args_t>(args)...);
                    auto op = execution::connect(move(next_s), move(downstream));
                    execution::start(op);
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return execution::connect(upstream, let_recv<r_t>(fn, move(recv)));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), let_recv<r_t>(move(fn), move(recv)));
        }
    };

    template <typename fn_t>
    struct let_value_closure : sender_adaptor_closure<let_value_closure<fn_t>>
    {
        fn_t fn;

        template <sender s_t>
        auto operator()(s_t&& s) &&
        {
            return let_value_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto let_value(s_t&& s, fn_t fn)
    {
        return let_value_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    template <typename fn_t>
    [[nodiscard]] constexpr auto let_value(fn_t fn)
    {
        return let_value_closure<fn_t>(sender_adaptor_closure<let_value_closure<fn_t>>(), move(fn));
    }

    template <sender s_t, typename fn_t>
    struct let_error_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct let_recv
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                execution::set_value(move(downstream), forward<args_t>(args)...);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                try
                {
                    auto next_s = invoke(move(fn), forward<e_t>(e));
                    auto op = execution::connect(move(next_s), move(downstream));
                    execution::start(op);
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), let_recv<r_t>(move(fn), move(recv)));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto let_error(s_t&& s, fn_t fn)
    {
        return let_error_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    template <sender s_t, typename fn_t>
    struct let_stopped_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        fn_t fn;

        template <receiver r_t>
        struct let_recv
        {
            using receiver_concept = receiver_t;

            fn_t fn;
            r_t downstream;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                execution::set_value(move(downstream), forward<args_t>(args)...);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                try
                {
                    auto next_s = invoke(move(fn));
                    auto op = execution::connect(move(next_s), move(downstream));
                    execution::start(op);
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), let_recv<r_t>(move(fn), move(recv)));
        }
    };

    template <sender s_t, typename fn_t>
    [[nodiscard]] constexpr auto let_stopped(s_t&& s, fn_t fn)
    {
        return let_stopped_sender<remove_cvref_t<s_t>, fn_t>(forward<s_t>(s), move(fn));
    }

    // === starts_on / continues_on / on ===

    template <scheduler sch_t, sender s_t>
    [[nodiscard]] constexpr auto starts_on(sch_t sch, s_t&& s)
    {
        return let_value(sch.schedule(), [inner = forward<s_t>(s)]() mutable
        {
            return move(inner);
        });
    }

    template <scheduler sch_t, sender s_t>
    [[nodiscard]] constexpr auto on(sch_t sch, s_t&& s)
    {
        return starts_on(move(sch), forward<s_t>(s));
    }

    template <sender s_t, scheduler sch_t>
    struct continues_on_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        sch_t sch;

        template <receiver r_t>
        struct bridge_recv
        {
            using receiver_concept = receiver_t;

            sch_t sch;
            r_t downstream;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                auto next_s = execution::then(
                    sch.schedule(),
                    [tup = tuple<decay_t<args_t>...>(forward<args_t>(args)...), r = move(downstream)]() mutable
                    {
                        apply([&r](auto&... xs) noexcept
                        {
                            execution::set_value(move(r), move(xs)...);
                        }, tup);
                    }
                );
                struct dummy_recv
                {
                    using receiver_concept = receiver_t;
                    void set_value() noexcept
                    {
                    }
                    template <typename e_t>
                    void set_error(e_t&&) noexcept
                    {
                    }
                    void set_stopped() noexcept
                    {
                    }
                };
                auto op = execution::connect(move(next_s), dummy_recv());
                execution::start(op);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), bridge_recv<r_t>(sch, move(recv)));
        }
    };

    template <sender s_t, scheduler sch_t>
    [[nodiscard]] constexpr auto continues_on(s_t&& s, sch_t sch)
    {
        return continues_on_sender<remove_cvref_t<s_t>, sch_t>(forward<s_t>(s), move(sch));
    }

    // === bulk ===

    template <sender s_t, typename shape_t, typename fn_t>
    struct bulk_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        s_t upstream;
        shape_t shape;
        fn_t fn;

        template <receiver r_t>
        struct bulk_recv
        {
            using receiver_concept = receiver_t;

            shape_t shape;
            fn_t fn;
            r_t downstream;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                try
                {
                    for (shape_t i = shape_t(0); i < shape; ++i)
                    {
                        invoke(fn, i, args...);
                    }
                    execution::set_value(move(downstream), forward<args_t>(args)...);
                }
                catch (...)
                {
                    execution::set_error(move(downstream), current_exception());
                }
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                execution::set_error(move(downstream), forward<e_t>(e));
            }

            void set_stopped() noexcept
            {
                execution::set_stopped(move(downstream));
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            return execution::connect(upstream, bulk_recv<r_t>(shape, fn, move(recv)));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return execution::connect(move(upstream), bulk_recv<r_t>(shape, move(fn), move(recv)));
        }
    };

    template <sender s_t, typename shape_t, typename fn_t>
        requires (!is_execution_policy_v<shape_t>)
    [[nodiscard]] constexpr auto bulk(s_t&& s, shape_t shape, fn_t fn)
    {
        return bulk_sender<remove_cvref_t<s_t>, shape_t, fn_t>(forward<s_t>(s), shape, move(fn));
    }

    template <sender s_t, typename policy_t, typename shape_t, typename fn_t>
        requires is_execution_policy_v<policy_t>
    [[nodiscard]] constexpr auto bulk(s_t&& s, policy_t, shape_t shape, fn_t fn)
    {
        return bulk_sender<remove_cvref_t<s_t>, shape_t, fn_t>(forward<s_t>(s), shape, move(fn));
    }

    // === when_all ===

    namespace detail
    {
        template <typename s_t>
        struct sender_value_capture
        {
            struct probe_recv
            {
                using receiver_concept = receiver_t;

                template <typename... ts>
                void set_value(ts&&...) noexcept
                {
                }

                template <typename e_t>
                void set_error(e_t&&) noexcept
                {
                }

                void set_stopped() noexcept
                {
                }
            };

            static auto deduce_tuple()
            {
                if constexpr (requires
                {
                    typename remove_cvref_t<s_t>::value_tuple;
                })
                {
                    return typename remove_cvref_t<s_t>::value_tuple();
                }
                else
                {
                    return tuple<>();
                }
            }
        };

        template <typename t>
        struct single_result_slot
        {
            optional<t> val;
            bool has_val = false;
        };

        template <size_t idx_v, typename state_t>
        struct when_all_recv
        {
            using receiver_concept = receiver_t;

            state_t* st = nullptr;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                if constexpr (sizeof...(args_t) == 1)
                {
                    auto& slot = get<idx_v>(st->slots);
                    slot.emplace(forward<args_t>(args)...);
                }
                st->arrive_one(0u);
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                st->record_error(forward<e_t>(e));
                st->arrive_one(1u);
            }

            void set_stopped() noexcept
            {
                st->arrive_one(2u);
            }
        };
    }

    template <sender... ss_t>
    struct when_all_sender
    {
        using sender_concept = sender_t;
        using value_tuple = decltype(tuple_cat(declval<typename remove_cvref_t<ss_t>::value_tuple>()...));

        tuple<ss_t...> senders;

        template <typename s_t>
        struct slot_for
        {
            struct probe
            {
                using receiver_concept = receiver_t;
                void set_value() noexcept
                {
                }
                template <typename v_t>
                void set_value(v_t&&) noexcept
                {
                }
                template <typename e_t>
                void set_error(e_t&&) noexcept
                {
                }
                void set_stopped() noexcept
                {
                }
            };

            template <typename t>
            static auto helper()
            {
                if constexpr (requires
                {
                    typename t::value_tuple;
                })
                {
                    return typename t::value_tuple();
                }
                else
                {
                    return tuple<>();
                }
            }

            using tuple_t = decltype(helper<remove_cvref_t<s_t>>());
        };

        template <receiver r_t>
        struct op_state
        {
            using operation_state_concept = operation_state_t;

            static constexpr size_t count = sizeof...(ss_t);

            struct shared_data
            {
                tuple<optional<typename slot_for<ss_t>::tuple_t>...> slots;
                atomic<size_t> remaining = atomic<size_t>(count);
                atomic<unsigned int> status = atomic<unsigned int>(0u);
                mutex err_mtx = mutex();
                exception_ptr err;
                r_t downstream;

                explicit shared_data(r_t&& r)
                    : downstream(move(r))
                {
                }

                template <typename e_t>
                void record_error(e_t&& e) noexcept
                {
                    lock_guard<mutex> lg(err_mtx);
                    if (!err)
                    {
                        if constexpr (is_same_v<remove_cvref_t<e_t>, exception_ptr>)
                        {
                            err = forward<e_t>(e);
                        }
                        else
                        {
                            err = make_exception_ptr(forward<e_t>(e));
                        }
                    }
                }

                void arrive_one(unsigned int kind) noexcept
                {
                    if (kind != 0u)
                    {
                        unsigned int exp = 0u;
                        (void)status.compare_exchange_strong(exp, kind, memory_order_acq_rel);
                    }
                    if (remaining.fetch_sub(1u, memory_order_acq_rel) == 1u)
                    {
                        unsigned int const st = status.load(memory_order_acquire);
                        if (st == 1u)
                        {
                            execution::set_error(move(downstream), move(err));
                        }
                        else if (st == 2u)
                        {
                            execution::set_stopped(move(downstream));
                        }
                        else
                        {
                            emit_all(make_index_sequence<count>());
                        }
                    }
                }

                template <size_t... is>
                void emit_all(index_sequence<is...>) noexcept
                {
                    auto combined = tuple_cat(move(*get<is>(slots))...);
                    apply([this](auto&... xs) noexcept
                    {
                        execution::set_value(move(downstream), move(xs)...);
                    }, combined);
                }
            };

            template <size_t i>
            struct child_recv
            {
                using receiver_concept = receiver_t;

                shared_data* sd = nullptr;

                template <typename... args_t>
                void set_value(args_t&&... args) noexcept
                {
                    using tup_t = typename slot_for<tuple_element_t<i, tuple<ss_t...>>>::tuple_t;
                    get<i>(sd->slots).emplace(tup_t(forward<args_t>(args)...));
                    sd->arrive_one(0u);
                }

                template <typename e_t>
                void set_error(e_t&& e) noexcept
                {
                    sd->record_error(forward<e_t>(e));
                    sd->arrive_one(1u);
                }

                void set_stopped() noexcept
                {
                    sd->arrive_one(2u);
                }
            };

            template <typename idx_seq_t>
            struct ops_tuple_helper;

            template <size_t... is>
            struct ops_tuple_helper<index_sequence<is...>>
            {
                using type = tuple<connect_result_t<ss_t, child_recv<is>>...>;

                static auto make(tuple<ss_t...>& ss, shared_data* sd) -> type
                {
                    return type(execution::connect(move(get<is>(ss)), child_recv<is>(sd))...);
                }
            };

            using ops_tuple_t = typename ops_tuple_helper<index_sequence_for<ss_t...>>::type;

            shared_data sd;
            ops_tuple_t ops;

            op_state(tuple<ss_t...>&& ss, r_t&& r)
                : sd(move(r))
                , ops(ops_tuple_helper<index_sequence_for<ss_t...>>::make(ss, &sd))
            {
            }

            void start() noexcept
            {
                if constexpr (count == 0)
                {
                    execution::set_value(move(sd.downstream));
                }
                else
                {
                    apply([](auto&... op) noexcept
                    {
                        (execution::start(op), ...);
                    }, ops);
                }
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const&
        {
            tuple<ss_t...> copy_ss(senders);
            return op_state<r_t>(move(copy_ss), move(recv));
        }

        template <receiver r_t>
        auto connect(r_t recv) &&
        {
            return op_state<r_t>(move(senders), move(recv));
        }
    };

    template <sender... ss_t>
    [[nodiscard]] constexpr auto when_all(ss_t&&... ss) -> when_all_sender<remove_cvref_t<ss_t>...>
    {
        return when_all_sender<remove_cvref_t<ss_t>...>(tuple<remove_cvref_t<ss_t>...>(forward<ss_t>(ss)...));
    }

    // === split ===

    template <sender s_t>
    struct split_sender
    {
        using sender_concept = sender_t;
        using value_tuple = typename remove_cvref_t<s_t>::value_tuple;

        struct shared_state
        {
            mutex mtx = mutex();
            condition_variable cv = condition_variable();
            atomic<unsigned int> refs = atomic<unsigned int>(1u);
            bool started = false;
            bool done = false;
            bool stopped = false;
            exception_ptr err;
            optional<value_tuple> val;
            s_t upstream;

            explicit shared_state(s_t&& s)
                : upstream(move(s))
            {
            }

            void add_ref() noexcept
            {
                refs.fetch_add(1u, memory_order_relaxed);
            }

            void release() noexcept
            {
                if (refs.fetch_sub(1u, memory_order_acq_rel) == 1u)
                {
                    this->~shared_state();
                    luna::pal::heap_free(this, alignof(shared_state));
                }
            }

            void ensure_started() noexcept
            {
                bool run = false;
                {
                    lock_guard<mutex> lg(mtx);
                    if (!started)
                    {
                        started = true;
                        run = true;
                    }
                }
                if (!run)
                {
                    return;
                }
                struct split_recv
                {
                    using receiver_concept = receiver_t;
                    shared_state* st = nullptr;

                    template <typename... args_t>
                    void set_value(args_t&&... args) noexcept
                    {
                        {
                            lock_guard<mutex> lg(st->mtx);
                            st->val.emplace(forward<args_t>(args)...);
                            st->done = true;
                        }
                        st->cv.notify_all();
                    }

                    template <typename e_t>
                    void set_error(e_t&& e) noexcept
                    {
                        {
                            lock_guard<mutex> lg(st->mtx);
                            if constexpr (is_same_v<remove_cvref_t<e_t>, exception_ptr>)
                            {
                                st->err = forward<e_t>(e);
                            }
                            else
                            {
                                st->err = make_exception_ptr(forward<e_t>(e));
                            }
                            st->done = true;
                        }
                        st->cv.notify_all();
                    }

                    void set_stopped() noexcept
                    {
                        {
                            lock_guard<mutex> lg(st->mtx);
                            st->stopped = true;
                            st->done = true;
                        }
                        st->cv.notify_all();
                    }
                };
                auto op = execution::connect(move(upstream), split_recv(this));
                execution::start(op);
            }
        };

        shared_state* state = nullptr;

        explicit split_sender(s_t s)
        {
            void* mem = luna::pal::heap_alloc(sizeof(shared_state), alignof(shared_state));
            if (!mem)
            {
                throw bad_alloc();
            }
            state = construct_at(static_cast<shared_state*>(mem), move(s));
        }

        split_sender(split_sender const& other) noexcept
            : state(other.state)
        {
            if (state)
            {
                state->add_ref();
            }
        }

        split_sender(split_sender&& other) noexcept
            : state(other.state)
        {
            other.state = nullptr;
        }

        ~split_sender()
        {
            if (state)
            {
                state->release();
            }
        }

        auto operator=(split_sender const& other) noexcept -> split_sender&
        {
            if (this != &other)
            {
                if (other.state)
                {
                    other.state->add_ref();
                }
                if (state)
                {
                    state->release();
                }
                state = other.state;
            }
            return *this;
        }

        auto operator=(split_sender&& other) noexcept -> split_sender&
        {
            if (this != &other)
            {
                if (state)
                {
                    state->release();
                }
                state = other.state;
                other.state = nullptr;
            }
            return *this;
        }

        template <receiver r_t>
        struct op_state
        {
            using operation_state_concept = operation_state_t;

            shared_state* state = nullptr;
            r_t recv;

            void start() noexcept
            {
                state->ensure_started();
                {
                    unique_lock<mutex> lk(state->mtx);
                    state->cv.wait(lk, [this]() noexcept -> bool
                    {
                        return state->done;
                    });
                }
                if (state->err)
                {
                    execution::set_error(move(recv), state->err);
                }
                else if (state->stopped)
                {
                    execution::set_stopped(move(recv));
                }
                else
                {
                    value_tuple copy_v(*state->val);
                    apply([this](auto&... xs) noexcept
                    {
                        execution::set_value(move(recv), move(xs)...);
                    }, copy_v);
                }
            }
        };

        template <receiver r_t>
        auto connect(r_t recv) const noexcept
        {
            return op_state<r_t>(state, move(recv));
        }
    };

    template <sender s_t>
    [[nodiscard]] inline auto split(s_t&& s) -> split_sender<remove_cvref_t<s_t>>
    {
        return split_sender<remove_cvref_t<s_t>>(forward<s_t>(s));
    }

    // === run_loop ===

    class run_loop
    {
      public:

        struct task_node
        {
            task_node* next = nullptr;
            void (*exec_fn)(task_node*) noexcept = nullptr;
        };

        run_loop() noexcept = default;
        run_loop(run_loop const&) = delete;
        auto operator=(run_loop const&) -> run_loop& = delete;

        class scheduler
        {
          public:

            using scheduler_concept = scheduler_t;

            struct schedule_sender
            {
                using sender_concept = sender_t;
                using value_tuple = tuple<>;
                using completion_signatures = execution::completion_signatures<set_value_t()>;

                run_loop* loop = nullptr;

                template <receiver r_t>
                struct op_state final : task_node
                {
                    using operation_state_concept = operation_state_t;

                    run_loop* loop = nullptr;
                    r_t recv;

                    op_state(run_loop* l, r_t&& r) noexcept
                        : loop(l)
                        , recv(move(r))
                    {
                        this->exec_fn = &do_exec;
                    }

                    static void do_exec(task_node* n) noexcept
                    {
                        auto* self = static_cast<op_state*>(n);
                        auto tok = execution::get_stop_token(execution::get_env(self->recv));
                        if (tok.stop_requested())
                        {
                            execution::set_stopped(move(self->recv));
                        }
                        else
                        {
                            execution::set_value(move(self->recv));
                        }
                    }

                    void start() noexcept
                    {
                        loop->push_back(this);
                    }
                };

                template <receiver r_t>
                auto connect(r_t recv) const noexcept
                {
                    return op_state<r_t>(loop, move(recv));
                }
            };

            [[nodiscard]] auto schedule() const noexcept -> schedule_sender
            {
                return schedule_sender(loop_);
            }

            [[nodiscard]] friend constexpr auto operator==(
                scheduler const&,
                scheduler const&
            ) noexcept -> bool = default;

          private:

            friend class run_loop;

            explicit scheduler(run_loop* l) noexcept
                : loop_(l)
            {
            }

            run_loop* loop_ = nullptr;
        };

        [[nodiscard]] auto get_scheduler() noexcept -> scheduler
        {
            return scheduler(this);
        }

        void run()
        {
            while (task_node* t = pop_front())
            {
                t->exec_fn(t);
            }
        }

        void finish()
        {
            lock_guard<mutex> lg(mtx_);
            finishing_ = true;
            cv_.notify_all();
        }

      private:

        void push_back(task_node* t)
        {
            lock_guard<mutex> lg(mtx_);
            t->next = nullptr;
            if (tail_)
            {
                tail_->next = t;
            }
            else
            {
                head_ = t;
            }
            tail_ = t;
            cv_.notify_one();
        }

        [[nodiscard]] auto pop_front() -> task_node*
        {
            unique_lock<mutex> lk(mtx_);
            cv_.wait(lk, [this]() noexcept -> bool
            {
                return head_ != nullptr || finishing_;
            });
            if (!head_)
            {
                return nullptr;
            }
            task_node* t = head_;
            head_ = head_->next;
            if (!head_)
            {
                tail_ = nullptr;
            }
            t->next = nullptr;
            return t;
        }

        mutex mtx_ = mutex();
        condition_variable cv_ = condition_variable();
        task_node* head_ = nullptr;
        task_node* tail_ = nullptr;
        bool finishing_ = false;
    };

    // === pal_thread_pool & io_scheduler (over luna::pal::io_queue & thread_spawn) ===

    class pal_thread_pool
    {
      public:

        struct work_item : luna::pal::io_op
        {
            void (*run_fn)(work_item*) noexcept = nullptr;
        };

        explicit pal_thread_pool(size_t num_threads = 0u)
        {
            if (num_threads == 0u)
            {
                unsigned int hc = luna::pal::hardware_concurrency();
                num_threads = hc > 0u ? static_cast<size_t>(hc) : 2u;
            }
            (void)queue_.create(static_cast<luna::pal::u32>(num_threads));
            void* mem = luna::pal::heap_alloc(
                sizeof(luna::pal::thread_handle) * num_threads,
                alignof(luna::pal::thread_handle)
            );
            if (!mem)
            {
                throw bad_alloc();
            }
            threads_ = static_cast<luna::pal::thread_handle*>(mem);
            thread_count_ = num_threads;
            for (size_t i = 0; i < num_threads; ++i)
            {
                threads_[i] = luna::pal::thread_spawn(&worker_entry, this);
            }
        }

        pal_thread_pool(pal_thread_pool const&) = delete;
        auto operator=(pal_thread_pool const&) -> pal_thread_pool& = delete;

        ~pal_thread_pool()
        {
            stop();
        }

        void stop() noexcept
        {
            if (stopped_.exchange(true, memory_order_acq_rel))
            {
                return;
            }
            for (size_t i = 0; i < thread_count_; ++i)
            {
                auto* sentinel = static_cast<work_item*>(
                    luna::pal::heap_alloc(sizeof(work_item), alignof(work_item))
                );
                if (sentinel)
                {
                    *sentinel = work_item();
                    sentinel->user_tag = 1ull;
                    (void)queue_.submit(sentinel);
                }
            }
            for (size_t i = 0; i < thread_count_; ++i)
            {
                if (threads_[i].valid())
                {
                    (void)luna::pal::thread_join(threads_[i]);
                }
            }
            if (threads_)
            {
                luna::pal::heap_free(threads_, alignof(luna::pal::thread_handle));
                threads_ = nullptr;
                thread_count_ = 0u;
            }
            queue_.destroy();
        }

        void submit(work_item* item) noexcept
        {
            if (!item)
            {
                return;
            }
            item->user_tag = 0ull;
            (void)queue_.submit(item);
        }

        class scheduler
        {
          public:

            using scheduler_concept = scheduler_t;

            struct schedule_sender
            {
                using sender_concept = sender_t;
                using value_tuple = tuple<>;
                using completion_signatures = execution::completion_signatures<set_value_t()>;

                pal_thread_pool* pool = nullptr;

                template <receiver r_t>
                struct op_state final : work_item
                {
                    using operation_state_concept = operation_state_t;

                    pal_thread_pool* pool = nullptr;
                    r_t recv;

                    op_state(pal_thread_pool* p, r_t&& r) noexcept
                        : pool(p)
                        , recv(move(r))
                    {
                        this->run_fn = &exec;
                    }

                    static void exec(work_item* w) noexcept
                    {
                        auto* self = static_cast<op_state*>(w);
                        execution::set_value(move(self->recv));
                    }

                    void start() noexcept
                    {
                        pool->submit(this);
                    }
                };

                template <receiver r_t>
                auto connect(r_t recv) const noexcept
                {
                    return op_state<r_t>(pool, move(recv));
                }
            };

            [[nodiscard]] auto schedule() const noexcept -> schedule_sender
            {
                return schedule_sender(pool_);
            }

            [[nodiscard]] friend constexpr auto operator==(
                scheduler const&,
                scheduler const&
            ) noexcept -> bool = default;

          private:

            friend class pal_thread_pool;

            explicit scheduler(pal_thread_pool* p) noexcept
                : pool_(p)
            {
            }

            pal_thread_pool* pool_ = nullptr;
        };

        [[nodiscard]] auto get_scheduler() noexcept -> scheduler
        {
            return scheduler(this);
        }

      private:

        static void worker_entry(void* p) noexcept
        {
            auto* self = static_cast<pal_thread_pool*>(p);
            self->worker_loop();
        }

        void worker_loop() noexcept
        {
            for (;;)
            {
                luna::pal::io_op* op = nullptr;
                luna::pal::pal_status st = queue_.poll_one(op, luna::pal::config::infinite_timeout);
                if (st != luna::pal::pal_status::ok || !op)
                {
                    if (stopped_.load(memory_order_acquire))
                    {
                        break;
                    }
                    continue;
                }
                auto* item = static_cast<work_item*>(op);
                if (item->user_tag == 1ull)
                {
                    luna::pal::heap_free(item, alignof(work_item));
                    break;
                }
                if (item->run_fn)
                {
                    item->run_fn(item);
                }
            }
        }

        luna::pal::io_queue queue_ = luna::pal::io_queue();
        luna::pal::thread_handle* threads_ = nullptr;
        size_t thread_count_ = 0u;
        atomic<bool> stopped_ = atomic<bool>(false);
    };

    using io_scheduler = pal_thread_pool::scheduler;

    // === sync_wait (std::this_thread::sync_wait and std::execution::sync_wait) ===

    namespace detail
    {
        template <typename t>
        struct sync_wait_state
        {
            mutex mtx = mutex();
            condition_variable cv = condition_variable();
            bool done = false;
            bool stopped = false;
            exception_ptr err;
            optional<t> result;
        };

        template <typename t>
        struct sync_wait_recv
        {
            using receiver_concept = receiver_t;

            sync_wait_state<t>* st = nullptr;

            template <typename... args_t>
            void set_value(args_t&&... args) noexcept
            {
                {
                    lock_guard<mutex> lg(st->mtx);
                    st->result.emplace(forward<args_t>(args)...);
                    st->done = true;
                }
                st->cv.notify_one();
            }

            template <typename e_t>
            void set_error(e_t&& e) noexcept
            {
                {
                    lock_guard<mutex> lg(st->mtx);
                    if constexpr (is_same_v<remove_cvref_t<e_t>, exception_ptr>)
                    {
                        st->err = forward<e_t>(e);
                    }
                    else
                    {
                        st->err = make_exception_ptr(forward<e_t>(e));
                    }
                    st->done = true;
                }
                st->cv.notify_one();
            }

            void set_stopped() noexcept
            {
                {
                    lock_guard<mutex> lg(st->mtx);
                    st->stopped = true;
                    st->done = true;
                }
                st->cv.notify_one();
            }
        };

        template <typename s_t>
        struct sync_wait_value_type
        {
            static auto probe_type()
            {
                if constexpr (requires
                {
                    typename remove_cvref_t<s_t>::value_tuple;
                })
                {
                    return typename remove_cvref_t<s_t>::value_tuple();
                }
                else
                {
                    return tuple<>();
                }
            }

            using default_t = decltype(probe_type());
        };
    }

    template <sender s_t>
    [[nodiscard]] inline auto sync_wait(s_t&& s)
    {
        using tup_t = typename detail::sync_wait_value_type<s_t>::default_t;
        detail::sync_wait_state<tup_t> st;
        auto op = execution::connect(forward<s_t>(s), detail::sync_wait_recv<tup_t>(&st));
        execution::start(op);
        {
            unique_lock<mutex> lk(st.mtx);
            st.cv.wait(lk, [&st]() noexcept -> bool
            {
                return st.done;
            });
        }
        if (st.err)
        {
            rethrow_exception(st.err);
        }
        if (st.stopped)
        {
            return optional<tup_t>();
        }
        return move(st.result);
    }
}

export namespace std::this_thread
{
    template <std::execution::sender s_t>
    [[nodiscard]] inline auto sync_wait(s_t&& s)
    {
        return std::execution::sync_wait(std::forward<s_t>(s));
    }
}
