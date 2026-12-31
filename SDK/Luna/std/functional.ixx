/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.vocab;
import std.limits;

export namespace std
{
    class bad_function_call : public exception
    {
      public:

        constexpr bad_function_call() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_function_call";
        }
    };

    template <class fn, class... args>
    constexpr auto invoke(fn&& f, args&&... a) noexcept(is_nothrow_invocable_v<fn, args...>)
        -> invoke_result_t<fn, args...>
    {
        return luna::traits_detail::invoke_impl(std::forward<fn>(f), std::forward<args>(a)...);
    }

    template <class r, class fn, class... args>
        requires is_invocable_r_v<r, fn, args...>
    constexpr auto invoke_r(fn&& f, args&&... a) noexcept(is_nothrow_invocable_r_v<r, fn, args...>) -> r
    {
        if constexpr (is_void_v<r>)
        {
            (void)luna::traits_detail::invoke_impl(std::forward<fn>(f), std::forward<args>(a)...);
        }
        else
        {
            return luna::traits_detail::invoke_impl(std::forward<fn>(f), std::forward<args>(a)...);
        }
    }

    template <class t>
    [[nodiscard]] constexpr auto ref(t& val) noexcept -> reference_wrapper<t>
    {
        return reference_wrapper<t>(val);
    }

    template <class t>
    [[nodiscard]] constexpr auto ref(reference_wrapper<t> val) noexcept -> reference_wrapper<t>
    {
        return val;
    }

    template <class t>
    auto ref(t const&&) -> void = delete;

    template <class t>
    [[nodiscard]] constexpr auto cref(t const& val) noexcept -> reference_wrapper<t const>
    {
        return reference_wrapper<t const>(val);
    }

    template <class t>
    [[nodiscard]] constexpr auto cref(reference_wrapper<t> val) noexcept -> reference_wrapper<t const>
    {
        return reference_wrapper<t const>(val.get());
    }

    template <class t>
    auto cref(t const&&) -> void = delete;

    struct identity
    {
        template <class t>
        [[nodiscard]] constexpr auto operator()(t&& val) const noexcept -> t&&
        {
            return std::forward<t>(val);
        }

        using is_transparent = void;
    };

    template <class t = void>
    struct plus
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a + b;
        }
    };

    template <>
    struct plus<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) + std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct minus
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a - b;
        }
    };

    template <>
    struct minus<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) - std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct multiplies
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a * b;
        }
    };

    template <>
    struct multiplies<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) * std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct divides
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a / b;
        }
    };

    template <>
    struct divides<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) / std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct modulus
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a % b;
        }
    };

    template <>
    struct modulus<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) % std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct negate
    {
        [[nodiscard]] constexpr auto operator()(t const& a) const -> t
        {
            return -a;
        }
    };

    template <>
    struct negate<void>
    {
        using is_transparent = void;

        template <class a_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a) const -> decltype(auto)
        {
            return -std::forward<a_t>(a);
        }
    };

    template <class t = void>
    struct equal_to
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a == b;
        }
    };

    template <>
    struct equal_to<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) == std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct not_equal_to
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a != b;
        }
    };

    template <>
    struct not_equal_to<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) != std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct greater
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a > b;
        }
    };

    template <>
    struct greater<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) > std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct less
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a < b;
        }
    };

    template <>
    struct less<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) < std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct greater_equal
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a >= b;
        }
    };

    template <>
    struct greater_equal<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) >= std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct less_equal
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a <= b;
        }
    };

    template <>
    struct less_equal<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) <= std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct logical_and
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a && b;
        }
    };

    template <>
    struct logical_and<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) && std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct logical_or
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> bool
        {
            return a || b;
        }
    };

    template <>
    struct logical_or<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> bool
        {
            return std::forward<a_t>(a) || std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct logical_not
    {
        [[nodiscard]] constexpr auto operator()(t const& a) const -> bool
        {
            return !a;
        }
    };

    template <>
    struct logical_not<void>
    {
        using is_transparent = void;

        template <class a_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a) const -> bool
        {
            return !std::forward<a_t>(a);
        }
    };

    template <class t = void>
    struct bit_and
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a & b;
        }
    };

    template <>
    struct bit_and<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) & std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct bit_or
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a | b;
        }
    };

    template <>
    struct bit_or<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) | std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct bit_xor
    {
        [[nodiscard]] constexpr auto operator()(t const& a, t const& b) const -> t
        {
            return a ^ b;
        }
    };

    template <>
    struct bit_xor<void>
    {
        using is_transparent = void;

        template <class a_t, class b_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a, b_t&& b) const -> decltype(auto)
        {
            return std::forward<a_t>(a) ^ std::forward<b_t>(b);
        }
    };

    template <class t = void>
    struct bit_not
    {
        [[nodiscard]] constexpr auto operator()(t const& a) const -> t
        {
            return ~a;
        }
    };

    template <>
    struct bit_not<void>
    {
        using is_transparent = void;

        template <class a_t>
        [[nodiscard]] constexpr auto operator()(a_t&& a) const -> decltype(auto)
        {
            return ~std::forward<a_t>(a);
        }
    };
}

namespace luna::fn_detail
{
    [[nodiscard]] constexpr auto splitmix64(std::uint64_t x) noexcept -> std::uint64_t
    {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }

    [[nodiscard]] constexpr auto hash_combine(std::size_t h, std::size_t v) noexcept -> std::size_t
    {
        return static_cast<std::size_t>(
            h ^ (splitmix64(static_cast<std::uint64_t>(v)) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))
        );
    }
}

export namespace std
{
    template <class t>
    struct hash;

    template <integral t>
    struct hash<t>
    {
        [[nodiscard]] constexpr auto operator()(t val) const noexcept -> size_t
        {
            return static_cast<size_t>(luna::fn_detail::splitmix64(static_cast<uint64_t>(val)));
        }
    };

    template <class t>
        requires is_enum_v<t>
    struct hash<t>
    {
        [[nodiscard]] constexpr auto operator()(t val) const noexcept -> size_t
        {
            return hash<underlying_type_t<t>>()(static_cast<underlying_type_t<t>>(val));
        }
    };

    template <>
    struct hash<float>
    {
        [[nodiscard]] constexpr auto operator()(float val) const noexcept -> size_t
        {
            float normalized = val == 0.0f ? 0.0f : val;
            uint32_t bits = bit_cast<uint32_t>(normalized);
            return static_cast<size_t>(luna::fn_detail::splitmix64(static_cast<uint64_t>(bits)));
        }
    };

    template <>
    struct hash<double>
    {
        [[nodiscard]] constexpr auto operator()(double val) const noexcept -> size_t
        {
            double normalized = val == 0.0 ? 0.0 : val;
            uint64_t bits = bit_cast<uint64_t>(normalized);
            return static_cast<size_t>(luna::fn_detail::splitmix64(bits));
        }
    };

    template <>
    struct hash<long double>
    {
        [[nodiscard]] constexpr auto operator()(long double val) const noexcept -> size_t
        {
            return hash<double>()(static_cast<double>(val));
        }
    };

    template <class t>
    struct hash<t*>
    {
        [[nodiscard]] auto operator()(t* p) const noexcept -> size_t
        {
            return static_cast<size_t>(
                luna::fn_detail::splitmix64(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(p)))
            );
        }
    };

    template <>
    struct hash<nullptr_t>
    {
        [[nodiscard]] constexpr auto operator()(nullptr_t) const noexcept -> size_t
        {
            return 0;
        }
    };

    template <>
    struct hash<type_index>
    {
        [[nodiscard]] auto operator()(type_index const& ti) const noexcept -> size_t
        {
            return ti.hash_code();
        }
    };

    template <>
    struct hash<error_code>
    {
        [[nodiscard]] auto operator()(error_code const& ec) const noexcept -> size_t
        {
            size_t h = hash<int>()(ec.value());
            return luna::fn_detail::hash_combine(h, hash<error_category const*>()(&ec.category()));
        }
    };

    template <>
    struct hash<error_condition>
    {
        [[nodiscard]] auto operator()(error_condition const& ec) const noexcept -> size_t
        {
            size_t h = hash<int>()(ec.value());
            return luna::fn_detail::hash_combine(h, hash<error_category const*>()(&ec.category()));
        }
    };

    template <class t, class d>
    struct hash<unique_ptr<t, d>>
    {
        [[nodiscard]] auto operator()(unique_ptr<t, d> const& p) const noexcept -> size_t
        {
            return hash<typename unique_ptr<t, d>::pointer>()(p.get());
        }
    };

    template <class t>
    struct hash<shared_ptr<t>>
    {
        [[nodiscard]] auto operator()(shared_ptr<t> const& p) const noexcept -> size_t
        {
            return hash<typename shared_ptr<t>::element_type*>()(p.get());
        }
    };

    template <class t>
    struct hash<optional<t>>
    {
        [[nodiscard]] constexpr auto operator()(optional<t> const& opt) const noexcept -> size_t
        {
            return opt.has_value() ? hash<remove_const_t<t>>()(*opt) : 0x5A5A5A5A5A5A5A5Aull;
        }
    };

    template <>
    struct hash<monostate>
    {
        [[nodiscard]] constexpr auto operator()(monostate) const noexcept -> size_t
        {
            return 0x123456789ABCDEF0ull;
        }
    };

    template <class... types>
    struct hash<variant<types...>>
    {
        [[nodiscard]] constexpr auto operator()(variant<types...> const& v) const noexcept -> size_t
        {
            if (v.valueless_by_exception())
            {
                return 0xDEADBEEFCAFEBABEull;
            }
            size_t hv = std::visit([](auto const& alt) -> size_t
            {
                return hash<remove_cvref_t<decltype(alt)>>()(alt);
            }, v);
            return luna::fn_detail::hash_combine(hash<size_t>()(v.index()), hv);
        }
    };

    template <size_t n>
    struct hash<bitset<n>>
    {
        [[nodiscard]] constexpr auto operator()(bitset<n> const& b) const noexcept -> size_t
        {
            size_t h = n;
            for (size_t i = 0; i < n; ++i)
            {
                if (b[i])
                {
                    h = luna::fn_detail::hash_combine(h, i + 1);
                }
            }
            return h;
        }
    };
}

namespace luna::fn_detail
{
    template <class pm>
    class mem_fn_t
    {
      public:

        constexpr explicit mem_fn_t(pm m) noexcept
            : pm_(m)
        {
        }

        template <class... args>
        constexpr auto operator()(args&&... ar) const noexcept(
            std::is_nothrow_invocable_v<pm, args...>
        ) -> std::invoke_result_t<pm, args...>
        {
            return std::invoke(pm_, std::forward<args>(ar)...);
        }

      private:

        pm pm_;
    };

    template <class fn>
    class not_fn_t
    {
      public:

        template <class f>
        constexpr explicit not_fn_t(f&& func)
            : fn_(std::forward<f>(func))
        {
        }

        template <class... args>
        constexpr auto operator()(args&&... ar) & -> decltype(!std::invoke(
            std::declval<fn&>(),
            std::forward<args>(ar)...
        ))
        {
            return !std::invoke(fn_, std::forward<args>(ar)...);
        }

        template <class... args>
        constexpr auto operator()(args&&... ar) const& -> decltype(!std::invoke(
            std::declval<fn const&>(),
            std::forward<args>(ar)...
        ))
        {
            return !std::invoke(fn_, std::forward<args>(ar)...);
        }

        template <class... args>
        constexpr auto operator()(args&&... ar) && -> decltype(!std::invoke(
            std::declval<fn&&>(),
            std::forward<args>(ar)...
        ))
        {
            return !std::invoke(std::move(fn_), std::forward<args>(ar)...);
        }

      private:

        fn fn_;
    };

    template <auto f>
    struct not_fn_nttp_t
    {
        template <class... args>
        constexpr auto operator()(args&&... ar) const -> decltype(!std::invoke(
            f,
            std::forward<args>(ar)...
        ))
        {
            return !std::invoke(f, std::forward<args>(ar)...);
        }
    };

    template <class fn, class bound_tup, bool is_front>
    class bind_fb_t
    {
      public:

        template <class f, class... b_args>
        constexpr explicit bind_fb_t(f&& func, b_args&&... ba)
            : fn_(std::forward<f>(func))
            , bound_(std::forward<b_args>(ba)...)
        {
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) & -> decltype(auto)
        {
            return call_impl(
                *this,
                std::make_index_sequence<std::tuple_size_v<bound_tup>>(),
                std::forward<call_args>(ca)...
            );
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) const& -> decltype(auto)
        {
            return call_impl(
                *this,
                std::make_index_sequence<std::tuple_size_v<bound_tup>>(),
                std::forward<call_args>(ca)...
            );
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) && -> decltype(auto)
        {
            return call_impl(
                std::move(*this),
                std::make_index_sequence<std::tuple_size_v<bound_tup>>(),
                std::forward<call_args>(ca)...
            );
        }

      private:

        template <class self_t, std::size_t... is, class... call_args>
        static constexpr auto call_impl(
            self_t&& self,
            std::index_sequence<is...>,
            call_args&&... ca
        ) -> decltype(auto)
        {
            if constexpr (is_front)
            {
                return std::invoke(
                    std::forward<self_t>(self).fn_,
                    std::get<is>(std::forward<self_t>(self).bound_)...,
                    std::forward<call_args>(ca)...
                );
            }
            else
            {
                return std::invoke(
                    std::forward<self_t>(self).fn_,
                    std::forward<call_args>(ca)...,
                    std::get<is>(std::forward<self_t>(self).bound_)...
                );
            }
        }

        fn fn_;
        bound_tup bound_;
    };

    template <auto f, class bound_tup, bool is_front>
    class bind_fb_nttp_t
    {
      public:

        template <class... b_args>
        constexpr explicit bind_fb_nttp_t(b_args&&... ba)
            : bound_(std::forward<b_args>(ba)...)
        {
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) const& -> decltype(auto)
        {
            return call_impl(
                bound_,
                std::make_index_sequence<std::tuple_size_v<bound_tup>>(),
                std::forward<call_args>(ca)...
            );
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) && -> decltype(auto)
        {
            return call_impl(
                std::move(bound_),
                std::make_index_sequence<std::tuple_size_v<bound_tup>>(),
                std::forward<call_args>(ca)...
            );
        }

      private:

        template <class tup_t, std::size_t... is, class... call_args>
        static constexpr auto call_impl(
            tup_t&& b,
            std::index_sequence<is...>,
            call_args&&... ca
        ) -> decltype(auto)
        {
            if constexpr (is_front)
            {
                return std::invoke(
                    f,
                    std::get<is>(std::forward<tup_t>(b))...,
                    std::forward<call_args>(ca)...
                );
            }
            else
            {
                return std::invoke(
                    f,
                    std::forward<call_args>(ca)...,
                    std::get<is>(std::forward<tup_t>(b))...
                );
            }
        }

        bound_tup bound_;
    };
}

export namespace std
{
    template <class m, class t>
    [[nodiscard]] constexpr auto mem_fn(m t::* pm) noexcept
    {
        return luna::fn_detail::mem_fn_t<m t::*>(pm);
    }

    template <class fn>
    [[nodiscard]] constexpr auto not_fn(fn&& f)
    {
        return luna::fn_detail::not_fn_t<decay_t<fn>>(std::forward<fn>(f));
    }

    template <auto f>
    [[nodiscard]] constexpr auto not_fn() noexcept
    {
        return luna::fn_detail::not_fn_nttp_t<f>();
    }

    template <class fn, class... args>
    [[nodiscard]] constexpr auto bind_front(fn&& f, args&&... ar)
    {
        return luna::fn_detail::bind_fb_t<decay_t<fn>, tuple<decay_t<args>...>, true>(
            std::forward<fn>(f),
            std::forward<args>(ar)...
        );
    }

    template <auto f, class... args>
    [[nodiscard]] constexpr auto bind_front(args&&... ar)
    {
        return luna::fn_detail::bind_fb_nttp_t<f, tuple<decay_t<args>...>, true>(
            std::forward<args>(ar)...
        );
    }

    template <class fn, class... args>
    [[nodiscard]] constexpr auto bind_back(fn&& f, args&&... ar)
    {
        return luna::fn_detail::bind_fb_t<decay_t<fn>, tuple<decay_t<args>...>, false>(
            std::forward<fn>(f),
            std::forward<args>(ar)...
        );
    }

    template <auto f, class... args>
    [[nodiscard]] constexpr auto bind_back(args&&... ar)
    {
        return luna::fn_detail::bind_fb_nttp_t<f, tuple<decay_t<args>...>, false>(
            std::forward<args>(ar)...
        );
    }

    template <class t>
    struct is_placeholder : integral_constant<int, 0>
    {
    };

    template <class t>
    struct is_placeholder<t const> : is_placeholder<t>
    {
    };

    template <class t>
    inline constexpr int is_placeholder_v = is_placeholder<t>::value;

    template <class t>
    struct is_bind_expression : false_type
    {
    };

    template <class t>
    struct is_bind_expression<t const> : is_bind_expression<t>
    {
    };

    template <class t>
    inline constexpr bool is_bind_expression_v = is_bind_expression<t>::value;
}

namespace luna::fn_detail
{
    template <int n>
    struct ph_t
    {
    };
}

export namespace std
{
    template <int n>
    struct is_placeholder<luna::fn_detail::ph_t<n>> : integral_constant<int, n>
    {
    };
}

export namespace std::placeholders
{
    inline constexpr luna::fn_detail::ph_t<1> _1 = luna::fn_detail::ph_t<1>();
    inline constexpr luna::fn_detail::ph_t<2> _2 = luna::fn_detail::ph_t<2>();
    inline constexpr luna::fn_detail::ph_t<3> _3 = luna::fn_detail::ph_t<3>();
    inline constexpr luna::fn_detail::ph_t<4> _4 = luna::fn_detail::ph_t<4>();
    inline constexpr luna::fn_detail::ph_t<5> _5 = luna::fn_detail::ph_t<5>();
    inline constexpr luna::fn_detail::ph_t<6> _6 = luna::fn_detail::ph_t<6>();
    inline constexpr luna::fn_detail::ph_t<7> _7 = luna::fn_detail::ph_t<7>();
    inline constexpr luna::fn_detail::ph_t<8> _8 = luna::fn_detail::ph_t<8>();
}

namespace luna::fn_detail
{
    template <class arg_t, class call_tup>
    constexpr auto eval_bound_arg(arg_t&& a, call_tup&& ct) -> decltype(auto)
    {
        using d_t = std::remove_cvref_t<arg_t>;
        constexpr int ph = std::is_placeholder_v<d_t>;
        if constexpr (ph > 0)
        {
            return std::get<static_cast<std::size_t>(ph - 1)>(std::forward<call_tup>(ct));
        }
        else if constexpr (std::is_bind_expression_v<d_t>)
        {
            return std::apply(std::forward<arg_t>(a), std::forward<call_tup>(ct));
        }
        else
        {
            return std::forward<arg_t>(a);
        }
    }

    template <class fn, class bound_tup>
    class bind_t
    {
      public:

        template <class f, class... b_args>
        constexpr explicit bind_t(f&& func, b_args&&... ba)
            : fn_(std::forward<f>(func))
            , bound_(std::forward<b_args>(ba)...)
        {
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) -> decltype(auto)
        {
            return call_impl(
                *this,
                std::forward_as_tuple(std::forward<call_args>(ca)...),
                std::make_index_sequence<std::tuple_size_v<bound_tup>>()
            );
        }

        template <class... call_args>
        constexpr auto operator()(call_args&&... ca) const -> decltype(auto)
        {
            return call_impl(
                *this,
                std::forward_as_tuple(std::forward<call_args>(ca)...),
                std::make_index_sequence<std::tuple_size_v<bound_tup>>()
            );
        }

      private:

        template <class self_t, class call_tup, std::size_t... is>
        static constexpr auto call_impl(
            self_t&& self,
            call_tup&& ct,
            std::index_sequence<is...>
        ) -> decltype(auto)
        {
            return std::invoke(
                self.fn_,
                eval_bound_arg(std::get<is>(self.bound_), ct)...
            );
        }

        fn fn_;
        bound_tup bound_;
    };
}

export namespace std
{
    template <class fn, class bound_tup>
    struct is_bind_expression<luna::fn_detail::bind_t<fn, bound_tup>> : true_type
    {
    };

    template <class fn, class... args>
    [[nodiscard]] constexpr auto bind(fn&& f, args&&... ar)
    {
        return luna::fn_detail::bind_t<decay_t<fn>, tuple<decay_t<args>...>>(
            std::forward<fn>(f),
            std::forward<args>(ar)...
        );
    }

    template <class t>
    struct nontype_t
    {
        explicit nontype_t() = default;
    };

    template <auto v>
    inline constexpr nontype_t<decltype(v)> nontype = nontype_t<decltype(v)>();
}

namespace luna::fn_detail
{
    template <bool is_const, bool is_noexcept, class r, class... args>
    class fn_ref_base
    {
        using invoke_fn_t = r (*)(void*, args...) noexcept(is_noexcept);

      public:

        constexpr fn_ref_base(fn_ref_base const&) noexcept = default;
        constexpr auto operator=(fn_ref_base const&) noexcept -> fn_ref_base& = default;

        template <class fn>
            requires (!std::is_same_v<std::remove_cvref_t<fn>, fn_ref_base>)
                && (!std::is_pointer_v<std::remove_cvref_t<fn>>)
                && (is_noexcept ? std::is_nothrow_invocable_r_v<
                    r,
                    std::conditional_t<is_const, std::remove_reference_t<fn> const&, std::remove_reference_t<fn>&>,
                    args...
                > : std::is_invocable_r_v<
                    r,
                    std::conditional_t<is_const, std::remove_reference_t<fn> const&, std::remove_reference_t<fn>&>,
                    args...
                >)
        constexpr fn_ref_base(fn&& f) noexcept
            : obj_(const_cast<void*>(static_cast<void const*>(std::addressof(f))))
            , fn_([](void* p, args... ar) noexcept(is_noexcept) -> r
            {
                using target_t = std::conditional_t<
                    is_const,
                    std::remove_reference_t<fn> const,
                    std::remove_reference_t<fn>
                >;
                if constexpr (std::is_void_v<r>)
                {
                    (void)std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
                else
                {
                    return std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
            })
        {
        }

        template <class fn>
            requires std::is_function_v<fn>
        constexpr fn_ref_base(fn* f) noexcept
            : obj_(reinterpret_cast<void*>(f))
            , fn_([](void* p, args... ar) noexcept(is_noexcept) -> r
            {
                if constexpr (std::is_void_v<r>)
                {
                    (void)reinterpret_cast<fn*>(p)(std::forward<args>(ar)...);
                }
                else
                {
                    return reinterpret_cast<fn*>(p)(std::forward<args>(ar)...);
                }
            })
        {
        }

        constexpr auto operator()(args... ar) const noexcept(is_noexcept) -> r
        {
            return fn_(obj_, std::forward<args>(ar)...);
        }

      private:

        void* obj_ = nullptr;
        invoke_fn_t fn_ = nullptr;
    };

    template <bool is_copyable, bool is_const, bool is_noexcept, class r, class... args>
    class owning_fn_base
    {
        static constexpr std::size_t k_sbo = 24;

        struct vtable_t
        {
            r (*call)(void*, args...) noexcept(is_noexcept);
            void (*move_to)(void* dst_buf, void* src_buf, void*& dst_heap, void*& src_heap) noexcept;
            void (*copy_to)(void* dst_buf, void const* src_buf, void*& dst_heap, void const* src_heap);
            void (*destroy)(void* buf, void* heap) noexcept;
        };

      public:

        constexpr owning_fn_base() noexcept
        {
            zero_buf();
        }

        constexpr owning_fn_base(std::nullptr_t) noexcept
        {
            zero_buf();
        }

        template <class fn>
            requires (!std::is_same_v<std::remove_cvref_t<fn>, owning_fn_base>)
        owning_fn_base(fn&& f)
        {
            zero_buf();
            init_callable(std::forward<fn>(f));
        }

        owning_fn_base(owning_fn_base const& other)
            requires is_copyable
            : vt_(other.vt_)
            , on_heap_(other.on_heap_)
        {
            zero_buf();
            if (vt_ != nullptr)
            {
                vt_->copy_to(sbo_, other.sbo_, heap_, other.heap_);
            }
        }

        owning_fn_base(owning_fn_base&& other) noexcept
            : vt_(other.vt_)
            , on_heap_(other.on_heap_)
        {
            zero_buf();
            if (vt_ != nullptr)
            {
                vt_->move_to(sbo_, other.sbo_, heap_, other.heap_);
                other.vt_ = nullptr;
                other.on_heap_ = false;
            }
        }

        ~owning_fn_base() noexcept
        {
            reset();
        }

        auto operator=(owning_fn_base const& other) -> owning_fn_base&
            requires is_copyable
        {
            if (this != &other)
            {
                owning_fn_base tmp(other);
                swap(tmp);
            }
            return *this;
        }

        auto operator=(owning_fn_base&& other) noexcept -> owning_fn_base&
        {
            if (this != &other)
            {
                reset();
                vt_ = other.vt_;
                on_heap_ = other.on_heap_;
                if (vt_ != nullptr)
                {
                    vt_->move_to(sbo_, other.sbo_, heap_, other.heap_);
                    other.vt_ = nullptr;
                    other.on_heap_ = false;
                }
            }
            return *this;
        }

        auto operator=(std::nullptr_t) noexcept -> owning_fn_base&
        {
            reset();
            return *this;
        }

        auto swap(owning_fn_base& other) noexcept -> void
        {
            if (this != &other)
            {
                owning_fn_base tmp(std::move(*this));
                *this = std::move(other);
                other = std::move(tmp);
            }
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return vt_ != nullptr;
        }

        [[nodiscard]] friend bool operator==(owning_fn_base const& f, std::nullptr_t) noexcept
        {
            return f.vt_ == nullptr;
        }

      protected:

        auto call_impl(args... ar) const noexcept(is_noexcept) -> r
        {
            if (vt_ == nullptr)
            {
                if constexpr (is_noexcept)
                {
                    std::terminate();
                }
                else
                {
                    std::throw_exception(std::bad_function_call());
                }
            }
            void* target = on_heap_ ? heap_ : const_cast<void*>(static_cast<void const*>(sbo_));
            return vt_->call(target, std::forward<args>(ar)...);
        }

      private:

        template <class fn>
        auto init_callable(fn&& f) -> void
        {
            using d_t = std::decay_t<fn>;
            if constexpr (sizeof(d_t) <= k_sbo && alignof(d_t) <= 8 && std::is_nothrow_move_constructible_v<d_t>)
            {
                static const vtable_t vt = make_sbo_vtable<d_t>();
                std::construct_at(reinterpret_cast<d_t*>(sbo_), std::forward<fn>(f));
                vt_ = &vt;
                on_heap_ = false;
            }
            else
            {
                static const vtable_t vt = make_heap_vtable<d_t>();
                heap_ = new d_t(std::forward<fn>(f));
                vt_ = &vt;
                on_heap_ = true;
            }
        }

        template <class d_t>
        static auto make_sbo_vtable() noexcept -> vtable_t
        {
            vtable_t vt;
            vt.call = [](void* p, args... ar) noexcept(is_noexcept) -> r
            {
                using target_t = std::conditional_t<is_const, d_t const, d_t>;
                if constexpr (std::is_void_v<r>)
                {
                    (void)std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
                else
                {
                    return std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
            };
            vt.move_to = [](void* db, void* sb, void*&, void*&) noexcept -> void
            {
                d_t* sp = std::launder(static_cast<d_t*>(sb));
                std::construct_at(static_cast<d_t*>(db), std::move(*sp));
                std::destroy_at(sp);
            };
            if constexpr (is_copyable)
            {
                vt.copy_to = [](void* db, void const* sb, void*&, void const*) -> void
                {
                    d_t const* sp = std::launder(static_cast<d_t const*>(sb));
                    std::construct_at(static_cast<d_t*>(db), *sp);
                };
            }
            else
            {
                vt.copy_to = nullptr;
            }
            vt.destroy = [](void* b, void*) noexcept -> void
            {
                std::destroy_at(std::launder(static_cast<d_t*>(b)));
            };
            return vt;
        }

        template <class d_t>
        static auto make_heap_vtable() noexcept -> vtable_t
        {
            vtable_t vt;
            vt.call = [](void* p, args... ar) noexcept(is_noexcept) -> r
            {
                using target_t = std::conditional_t<is_const, d_t const, d_t>;
                if constexpr (std::is_void_v<r>)
                {
                    (void)std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
                else
                {
                    return std::invoke(*static_cast<target_t*>(p), std::forward<args>(ar)...);
                }
            };
            vt.move_to = [](void*, void*, void*& dh, void*& sh) noexcept -> void
            {
                dh = sh;
                sh = nullptr;
            };
            if constexpr (is_copyable)
            {
                vt.copy_to = [](void*, void const*, void*& dh, void const* sh) -> void
                {
                    dh = new d_t(*static_cast<d_t const*>(sh));
                };
            }
            else
            {
                vt.copy_to = nullptr;
            }
            vt.destroy = [](void*, void* h) noexcept -> void
            {
                delete static_cast<d_t*>(h);
            };
            return vt;
        }

        auto reset() noexcept -> void
        {
            if (vt_ != nullptr)
            {
                vt_->destroy(sbo_, heap_);
                vt_ = nullptr;
                heap_ = nullptr;
                on_heap_ = false;
            }
        }

        auto zero_buf() noexcept -> void
        {
            for (std::size_t i = 0; i < k_sbo; ++i)
            {
                sbo_[i] = 0;
            }
        }

        union
        {
            alignas(8) unsigned char sbo_[k_sbo];
            void* heap_ = nullptr;
        };
        vtable_t const* vt_ = nullptr;
        bool on_heap_ = false;
    };
}

export namespace std
{
    template <class sig>
    class function_ref;

    template <class r, class... args>
    class function_ref<r(args...)> : public luna::fn_detail::fn_ref_base<false, false, r, args...>
    {
      public:

        using luna::fn_detail::fn_ref_base<false, false, r, args...>::fn_ref_base;
        using luna::fn_detail::fn_ref_base<false, false, r, args...>::operator();
    };

    template <class r, class... args>
    class function_ref<r(args...) const> : public luna::fn_detail::fn_ref_base<true, false, r, args...>
    {
      public:

        using luna::fn_detail::fn_ref_base<true, false, r, args...>::fn_ref_base;
        using luna::fn_detail::fn_ref_base<true, false, r, args...>::operator();
    };

    template <class r, class... args>
    class function_ref<r(args...) noexcept> : public luna::fn_detail::fn_ref_base<false, true, r, args...>
    {
      public:

        using luna::fn_detail::fn_ref_base<false, true, r, args...>::fn_ref_base;
        using luna::fn_detail::fn_ref_base<false, true, r, args...>::operator();
    };

    template <class r, class... args>
    class function_ref<r(args...) const noexcept> : public luna::fn_detail::fn_ref_base<true, true, r, args...>
    {
      public:

        using luna::fn_detail::fn_ref_base<true, true, r, args...>::fn_ref_base;
        using luna::fn_detail::fn_ref_base<true, true, r, args...>::operator();
    };

    template <class sig>
    class function;

    template <class r, class... args>
    class function<r(args...)> : public luna::fn_detail::owning_fn_base<true, true, false, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<true, true, false, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) const -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class sig>
    class move_only_function;

    template <class r, class... args>
    class move_only_function<r(args...)>
        : public luna::fn_detail::owning_fn_base<false, false, false, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<false, false, false, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class move_only_function<r(args...) const>
        : public luna::fn_detail::owning_fn_base<false, true, false, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<false, true, false, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) const -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class move_only_function<r(args...) noexcept>
        : public luna::fn_detail::owning_fn_base<false, false, true, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<false, false, true, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) noexcept -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class move_only_function<r(args...) const noexcept>
        : public luna::fn_detail::owning_fn_base<false, true, true, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<false, true, true, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) const noexcept -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class sig>
    class copyable_function;

    template <class r, class... args>
    class copyable_function<r(args...)>
        : public luna::fn_detail::owning_fn_base<true, false, false, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<true, false, false, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class copyable_function<r(args...) const>
        : public luna::fn_detail::owning_fn_base<true, true, false, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<true, true, false, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) const -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class copyable_function<r(args...) noexcept>
        : public luna::fn_detail::owning_fn_base<true, false, true, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<true, false, true, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) noexcept -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class r, class... args>
    class copyable_function<r(args...) const noexcept>
        : public luna::fn_detail::owning_fn_base<true, true, true, r, args...>
    {
        using base_t = luna::fn_detail::owning_fn_base<true, true, true, r, args...>;

      public:

        using result_type = r;
        using base_t::base_t;
        using base_t::operator=;

        auto operator()(args... ar) const noexcept -> r
        {
            return this->call_impl(std::forward<args>(ar)...);
        }
    };

    template <class fwd_it1, class pred_t = equal_to<>>
    class default_searcher
    {
      public:

        constexpr default_searcher(fwd_it1 pat_first, fwd_it1 pat_last, pred_t pred = pred_t())
            : first_(pat_first)
            , last_(pat_last)
            , pred_(std::move(pred))
        {
        }

        template <class fwd_it2>
        [[nodiscard]] constexpr auto operator()(fwd_it2 first, fwd_it2 last) const
            -> pair<fwd_it2, fwd_it2>
        {
            if (first_ == last_)
            {
                return pair<fwd_it2, fwd_it2>(first, first);
            }
            for (; first != last; ++first)
            {
                fwd_it2 cur = first;
                fwd_it1 pat = first_;
                while (pat != last_ && cur != last && pred_(*cur, *pat))
                {
                    ++cur;
                    ++pat;
                }
                if (pat == last_)
                {
                    return pair<fwd_it2, fwd_it2>(first, cur);
                }
                if (cur == last)
                {
                    break;
                }
            }
            return pair<fwd_it2, fwd_it2>(last, last);
        }

      private:

        fwd_it1 first_;
        fwd_it1 last_;
        pred_t pred_;
    };

    template <class ran_it1, class hash_t = hash<void>, class pred_t = equal_to<>>
    class boyer_moore_searcher
    {
      public:

        constexpr boyer_moore_searcher(
            ran_it1 pat_first,
            ran_it1 pat_last,
            hash_t = hash_t(),
            pred_t pred = pred_t()
        )
            : first_(pat_first)
            , last_(pat_last)
            , pred_(std::move(pred))
            , pat_len_(static_cast<size_t>(pat_last - pat_first))
        {
        }

        template <class ran_it2>
        [[nodiscard]] constexpr auto operator()(ran_it2 first, ran_it2 last) const
            -> pair<ran_it2, ran_it2>
        {
            if (pat_len_ == 0)
            {
                return pair<ran_it2, ran_it2>(first, first);
            }
            size_t text_len = static_cast<size_t>(last - first);
            if (text_len < pat_len_)
            {
                return pair<ran_it2, ran_it2>(last, last);
            }
            size_t pos = 0;
            while (pos <= text_len - pat_len_)
            {
                size_t j = pat_len_;
                while (j > 0 && pred_(first[pos + j - 1], first_[j - 1]))
                {
                    --j;
                }
                if (j == 0)
                {
                    return pair<ran_it2, ran_it2>(first + pos, first + pos + pat_len_);
                }
                size_t shift = 1;
                auto const& mismatch_val = first[pos + j - 1];
                for (size_t k = j - 1; k > 0; --k)
                {
                    if (pred_(mismatch_val, first_[k - 1]))
                    {
                        shift = j - k;
                        break;
                    }
                    if (k == 1)
                    {
                        shift = j;
                    }
                }
                pos += shift;
            }
            return pair<ran_it2, ran_it2>(last, last);
        }

      private:

        ran_it1 first_;
        ran_it1 last_;
        pred_t pred_;
        size_t pat_len_ = 0;
    };

    template <class ran_it1, class hash_t = hash<void>, class pred_t = equal_to<>>
    using boyer_moore_horspool_searcher = boyer_moore_searcher<ran_it1, hash_t, pred_t>;
}

export namespace luna
{
    using std::bad_function_call;
    using std::bind;
    using std::bind_back;
    using std::bind_front;
    using std::bit_and;
    using std::bit_not;
    using std::bit_or;
    using std::bit_xor;
    using std::boyer_moore_horspool_searcher;
    using std::boyer_moore_searcher;
    using std::copyable_function;
    using std::cref;
    using std::default_searcher;
    using std::divides;
    using std::equal_to;
    using std::function;
    using std::function_ref;
    using std::greater;
    using std::greater_equal;
    using std::hash;
    using std::identity;
    using std::invoke;
    using std::invoke_r;
    using std::is_bind_expression;
    using std::is_bind_expression_v;
    using std::is_placeholder;
    using std::is_placeholder_v;
    using std::less;
    using std::less_equal;
    using std::logical_and;
    using std::logical_not;
    using std::logical_or;
    using std::mem_fn;
    using std::minus;
    using std::modulus;
    using std::move_only_function;
    using std::multiplies;
    using std::negate;
    using std::nontype;
    using std::nontype_t;
    using std::not_equal_to;
    using std::not_fn;
    using std::plus;
    using std::ref;
}

static_assert(sizeof(std::function_ref<int(int)>) == 16 && alignof(std::function_ref<int(int)>) == 8);
