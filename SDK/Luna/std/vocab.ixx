/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.memory;

namespace luna::vocab_detail
{
    struct ignore_impl
    {
        template <class t>
        constexpr auto operator=(t const&) const noexcept -> ignore_impl const&
        {
            return *this;
        }
    };

    template <std::size_t idx, class t>
    struct tuple_leaf
    {
        [[no_unique_address]] t value;

        constexpr tuple_leaf()
            requires std::is_default_constructible_v<t>
            : value()
        {
        }

        template <class u>
            requires (!std::is_same_v<std::remove_cvref_t<u>, tuple_leaf>)
                && std::is_constructible_v<t, u>
        constexpr explicit tuple_leaf(u&& v)
            : value(std::forward<u>(v))
        {
        }
    };

    template <class seq, class... types>
    struct tuple_impl;

    template <std::size_t... is, class... types>
    struct tuple_impl<std::index_sequence<is...>, types...> : tuple_leaf<is, types>...
    {
        constexpr tuple_impl() = default;

        template <class... u_types>
            requires (sizeof...(types) >= 1)
                && (sizeof...(u_types) == sizeof...(types))
                && (std::is_constructible_v<types, u_types> && ...)
        constexpr explicit tuple_impl(u_types&&... vals)
            : tuple_leaf<is, types>(std::forward<u_types>(vals))...
        {
        }

        template <class... u_types>
            requires (sizeof...(u_types) == sizeof...(types))
                && (std::is_constructible_v<types, u_types const&> && ...)
        constexpr explicit tuple_impl(
            tuple_impl<std::index_sequence<is...>, u_types...> const& other
        )
            : tuple_leaf<is, types>(
                static_cast<tuple_leaf<is, u_types> const&>(other).value
            )...
        {
        }

        template <class... u_types>
            requires (sizeof...(u_types) == sizeof...(types))
                && (std::is_constructible_v<types, u_types&&> && ...)
        constexpr explicit tuple_impl(
            tuple_impl<std::index_sequence<is...>, u_types...>&& other
        )
            : tuple_leaf<is, types>(
                std::forward<u_types>(static_cast<tuple_leaf<is, u_types>&>(other).value)
            )...
        {
        }
    };

    template <std::size_t i, class t>
    [[nodiscard]] constexpr auto leaf_get(tuple_leaf<i, t>& leaf) noexcept -> t&
    {
        return leaf.value;
    }

    template <std::size_t i, class t>
    [[nodiscard]] constexpr auto leaf_get(tuple_leaf<i, t> const& leaf) noexcept -> t const&
    {
        return leaf.value;
    }

    template <std::size_t i, class t>
    [[nodiscard]] constexpr auto leaf_get(tuple_leaf<i, t>&& leaf) noexcept -> t&&
    {
        return std::forward<t>(leaf.value);
    }

    template <std::size_t i, class t>
    [[nodiscard]] constexpr auto leaf_get(tuple_leaf<i, t> const&& leaf) noexcept -> t const&&
    {
        return std::forward<t const>(leaf.value);
    }

    template <std::size_t i, class... ts>
    struct nth_type;

    template <class head, class... tail>
    struct nth_type<0, head, tail...>
    {
        using type = head;
    };

    template <std::size_t i, class head, class... tail>
    struct nth_type<i, head, tail...> : nth_type<i - 1, tail...>
    {
    };

    template <class target, std::size_t i, class... ts>
    [[nodiscard]] constexpr auto find_type_idx() noexcept -> std::size_t
    {
        if constexpr (i == sizeof...(ts))
        {
            return ~std::size_t(0);
        }
        else if constexpr (std::is_same_v<target, typename nth_type<i, ts...>::type>)
        {
            return i;
        }
        else
        {
            return find_type_idx<target, i + 1, ts...>();
        }
    }

    template <std::size_t... vals>
    [[nodiscard]] constexpr auto max_val() noexcept -> std::size_t
    {
        std::size_t m = 1;
        ((m = vals > m ? vals : m), ...);
        return m;
    }
}

export namespace std
{
    inline constexpr luna::vocab_detail::ignore_impl ignore = luna::vocab_detail::ignore_impl();

    template <class... types>
    class tuple;

    template <>
    class tuple<>
    {
      public:

        constexpr tuple() noexcept = default;

        constexpr auto swap(tuple&) noexcept -> void
        {
        }

        [[nodiscard]] constexpr auto operator==(tuple const&) const noexcept -> bool
        {
            return true;
        }

        [[nodiscard]] constexpr auto operator<=>(tuple const&) const noexcept -> strong_ordering
        {
            return strong_ordering::equal;
        }
    };

    template <class... types>
    class tuple
    {
        using impl_t = luna::vocab_detail::tuple_impl<index_sequence_for<types...>, types...>;
        impl_t impl_;

        template <class...>
        friend class tuple;

        template <size_t i, class... u_types>
        friend constexpr tuple_element_t<i, tuple<u_types...>>& get(tuple<u_types...>& t) noexcept;
        template <size_t i, class... u_types>
        friend constexpr tuple_element_t<i, tuple<u_types...>> const& get(tuple<u_types...> const& t) noexcept;
        template <size_t i, class... u_types>
        friend constexpr tuple_element_t<i, tuple<u_types...>>&& get(tuple<u_types...>&& t) noexcept;
        template <size_t i, class... u_types>
        friend constexpr tuple_element_t<i, tuple<u_types...>> const&& get(tuple<u_types...> const&& t) noexcept;

      public:

        constexpr tuple()
            requires (is_default_constructible_v<types> && ...)
            : impl_()
        {
        }

        constexpr tuple(types const&... vals)
            requires (sizeof...(types) >= 1)
                && (is_copy_constructible_v<types> && ...)
            : impl_(vals...)
        {
        }

        template <class... u_types>
            requires (sizeof...(u_types) == sizeof...(types))
                && (is_constructible_v<types, u_types> && ...)
                && (sizeof...(types) >= 1)
                && (!(sizeof...(u_types) == 1 && is_same_v<
                    remove_cvref_t<typename luna::vocab_detail::nth_type<0, u_types...>::type>,
                    tuple
                >))
        constexpr tuple(u_types&&... vals)
            : impl_(std::forward<u_types>(vals)...)
        {
        }

        tuple(tuple const&) = default;
        tuple(tuple&&) = default;

        template <class... u_types>
            requires (sizeof...(u_types) == sizeof...(types))
                && (is_constructible_v<types, u_types const&> && ...)
                && (!(is_same_v<types, u_types> && ...))
        constexpr tuple(tuple<u_types...> const& other)
            : impl_(other.impl_)
        {
        }

        template <class... u_types>
            requires (sizeof...(u_types) == sizeof...(types))
                && (is_constructible_v<types, u_types&&> && ...)
                && (!(is_same_v<types, u_types> && ...))
        constexpr tuple(tuple<u_types...>&& other)
            : impl_(std::move(other.impl_))
        {
        }

        constexpr auto operator=(tuple const& other) -> tuple&
            requires (is_copy_assignable_v<types> && ...)
        {
            if (this != &other)
            {
                assign_copy(other, index_sequence_for<types...>());
            }
            return *this;
        }

        constexpr auto operator=(tuple&& other) noexcept(
            (is_nothrow_move_assignable_v<types> && ...)
        ) -> tuple&
            requires (is_move_assignable_v<types> && ...)
        {
            if (this != &other)
            {
                assign_move(std::move(other), index_sequence_for<types...>());
            }
            return *this;
        }

        template <class... u_types>
            requires (sizeof...(types) >= 1)
                && (sizeof...(u_types) == sizeof...(types))
                && (is_assignable_v<types&, u_types const&> && ...)
                && (!(is_same_v<types, u_types> && ...))
        constexpr auto operator=(tuple<u_types...> const& other) -> tuple&
        {
            assign_copy(other, index_sequence_for<types...>());
            return *this;
        }

        template <class... u_types>
            requires (sizeof...(types) >= 1)
                && (sizeof...(u_types) == sizeof...(types))
                && (is_assignable_v<types&, u_types&&> && ...)
                && (!(is_same_v<types, u_types> && ...))
        constexpr auto operator=(tuple<u_types...>&& other) -> tuple&
        {
            assign_move(std::move(other), index_sequence_for<types...>());
            return *this;
        }

        constexpr auto swap(tuple& other) noexcept(
            (is_nothrow_swappable_v<types> && ...)
        ) -> void
        {
            swap_impl(other, index_sequence_for<types...>());
        }

      private:

        template <class other_t, size_t... is>
        constexpr auto assign_copy(other_t const& other, index_sequence<is...>) -> void
        {
            ((luna::vocab_detail::leaf_get<is>(impl_) =
                luna::vocab_detail::leaf_get<is>(other.impl_)), ...);
        }

        template <class other_t, size_t... is>
        constexpr auto assign_move(other_t&& other, index_sequence<is...>) -> void
        {
            ((luna::vocab_detail::leaf_get<is>(impl_) =
                std::forward<typename luna::vocab_detail::nth_type<is, types...>::type>(
                    luna::vocab_detail::leaf_get<is>(other.impl_)
                )), ...);
        }

        template <size_t... is>
        constexpr auto swap_impl(tuple& other, index_sequence<is...>) noexcept -> void
        {
            using std::swap;
            ((swap(
                luna::vocab_detail::leaf_get<is>(impl_),
                luna::vocab_detail::leaf_get<is>(other.impl_)
            )), ...);
        }
    };

    template <class... types>
    tuple(types...) -> tuple<types...>;

    template <class... types>
    struct tuple_size<tuple<types...>> : integral_constant<size_t, sizeof...(types)>
    {
    };

    template <size_t i, class... types>
    struct tuple_element<i, tuple<types...>>
    {
        using type = typename luna::vocab_detail::nth_type<i, types...>::type;
    };

    template <class... types, class alloc_t>
    struct uses_allocator<tuple<types...>, alloc_t> : true_type
    {
    };

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...>& t) noexcept
        -> tuple_element_t<i, tuple<types...>>&
    {
        return luna::vocab_detail::leaf_get<i>(t.impl_);
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...> const& t) noexcept
        -> tuple_element_t<i, tuple<types...>> const&
    {
        return luna::vocab_detail::leaf_get<i>(t.impl_);
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...>&& t) noexcept
        -> tuple_element_t<i, tuple<types...>>&&
    {
        return luna::vocab_detail::leaf_get<i>(std::move(t.impl_));
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...> const&& t) noexcept
        -> tuple_element_t<i, tuple<types...>> const&&
    {
        return luna::vocab_detail::leaf_get<i>(std::move(t.impl_));
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...>& tup) noexcept -> t&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx < sizeof...(types), "type not in tuple");
        return std::get<idx>(tup);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...> const& tup) noexcept -> t const&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx < sizeof...(types), "type not in tuple");
        return std::get<idx>(tup);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(tuple<types...>&& tup) noexcept -> t&&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx < sizeof...(types), "type not in tuple");
        return std::get<idx>(std::move(tup));
    }

    template <class... types>
    [[nodiscard]] constexpr auto make_tuple(types&&... vals) -> tuple<unwrap_ref_decay_t<types>...>
    {
        return tuple<unwrap_ref_decay_t<types>...>(std::forward<types>(vals)...);
    }

    template <class... types>
    [[nodiscard]] constexpr auto forward_as_tuple(types&&... vals) noexcept -> tuple<types&&...>
    {
        return tuple<types&&...>(std::forward<types>(vals)...);
    }

    template <class... types>
    [[nodiscard]] constexpr auto tie(types&... vals) noexcept -> tuple<types&...>
    {
        return tuple<types&...>(vals...);
    }

    template <class... types>
    constexpr auto swap(tuple<types...>& a, tuple<types...>& b) noexcept(noexcept(a.swap(b))) -> void
    {
        a.swap(b);
    }
}

namespace luna::vocab_detail
{
    template <class t1, class t2, std::size_t... is>
    [[nodiscard]] constexpr auto tuple_eq_impl(
        t1 const& a,
        t2 const& b,
        std::index_sequence<is...>
    ) -> bool
    {
        return ((std::get<is>(a) == std::get<is>(b)) && ...);
    }

    template <std::size_t i, std::size_t n, class t1, class t2>
    [[nodiscard]] constexpr auto tuple_cmp_impl(t1 const& a, t2 const& b)
    {
        if constexpr (i + 1 == n)
        {
            return std::synth_three_way(std::get<i>(a), std::get<i>(b));
        }
        else
        {
            auto c = std::synth_three_way(std::get<i>(a), std::get<i>(b));
            if (c != 0)
            {
                return c;
            }
            return tuple_cmp_impl<i + 1, n>(a, b);
        }
    }

    template <class fn, class tup, std::size_t... is>
    constexpr auto apply_impl(fn&& f, tup&& t, std::index_sequence<is...>) -> decltype(auto)
    {
        return luna::traits_detail::invoke_impl(
            std::forward<fn>(f),
            std::get<is>(std::forward<tup>(t))...
        );
    }

    template <class target, class tup, std::size_t... is>
    constexpr auto make_from_tuple_impl(tup&& t, std::index_sequence<is...>) -> target
    {
        return target(std::get<is>(std::forward<tup>(t))...);
    }

    template <class t1, class t2, std::size_t... i1, std::size_t... i2>
    constexpr auto tuple_cat2(
        t1&& a,
        t2&& b,
        std::index_sequence<i1...>,
        std::index_sequence<i2...>
    )
    {
        using res_t = std::tuple<
            std::tuple_element_t<i1, std::remove_cvref_t<t1>>...,
            std::tuple_element_t<i2, std::remove_cvref_t<t2>>...
        >;
        return res_t(
            std::get<i1>(std::forward<t1>(a))...,
            std::get<i2>(std::forward<t2>(b))...
        );
    }
}

export namespace std
{
    template <class... t1, class... t2>
        requires (sizeof...(t1) == sizeof...(t2))
    [[nodiscard]] constexpr auto operator==(tuple<t1...> const& a, tuple<t2...> const& b) -> bool
    {
        return luna::vocab_detail::tuple_eq_impl(a, b, index_sequence_for<t1...>());
    }

    template <class... t1, class... t2>
        requires (sizeof...(t1) == sizeof...(t2)) && (sizeof...(t1) > 0)
    [[nodiscard]] constexpr auto operator<=>(tuple<t1...> const& a, tuple<t2...> const& b)
    {
        return luna::vocab_detail::tuple_cmp_impl<0, sizeof...(t1)>(a, b);
    }

    template <class fn, class tup>
    constexpr auto apply(fn&& f, tup&& t) -> decltype(auto)
    {
        return luna::vocab_detail::apply_impl(
            std::forward<fn>(f),
            std::forward<tup>(t),
            make_index_sequence<tuple_size_v<remove_reference_t<tup>>>()
        );
    }

    template <class t, class tup>
    constexpr auto make_from_tuple(tup&& t_arg) -> t
    {
        return luna::vocab_detail::make_from_tuple_impl<t>(
            std::forward<tup>(t_arg),
            make_index_sequence<tuple_size_v<remove_reference_t<tup>>>()
        );
    }

    [[nodiscard]] constexpr auto tuple_cat() noexcept -> tuple<>
    {
        return tuple<>();
    }

    template <class tup>
    [[nodiscard]] constexpr auto tuple_cat(tup&& t)
    {
        return std::forward<tup>(t);
    }

    template <class t1, class t2, class... rest>
    [[nodiscard]] constexpr auto tuple_cat(t1&& a, t2&& b, rest&&... r)
    {
        auto merged = luna::vocab_detail::tuple_cat2(
            std::forward<t1>(a),
            std::forward<t2>(b),
            make_index_sequence<tuple_size_v<remove_cvref_t<t1>>>(),
            make_index_sequence<tuple_size_v<remove_cvref_t<t2>>>()
        );
        if constexpr (sizeof...(rest) == 0)
        {
            return merged;
        }
        else
        {
            return std::tuple_cat(std::move(merged), std::forward<rest>(r)...);
        }
    }
}

export namespace std
{
    struct nullopt_t
    {
        explicit constexpr nullopt_t(int) noexcept
        {
        }
    };

    inline constexpr nullopt_t nullopt = nullopt_t(0);

    class bad_optional_access : public exception
    {
      public:

        constexpr bad_optional_access() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_optional_access";
        }
    };
}

namespace luna::vocab_detail
{
    template <class t, bool trivial_dtor = std::is_trivially_destructible_v<t>>
    struct opt_storage
    {
        union
        {
            char dummy;
            t val;
        };
        bool engaged = false;

        constexpr opt_storage() noexcept
            : dummy(0)
            , engaged(false)
        {
        }

        template <class... args>
        constexpr explicit opt_storage(std::in_place_t, args&&... ar)
            : val(std::forward<args>(ar)...)
            , engaged(true)
        {
        }

        constexpr ~opt_storage() noexcept = default;
    };

    template <class t>
    struct opt_storage<t, false>
    {
        union
        {
            char dummy;
            t val;
        };
        bool engaged = false;

        constexpr opt_storage() noexcept
            : dummy(0)
            , engaged(false)
        {
        }

        template <class... args>
        constexpr explicit opt_storage(std::in_place_t, args&&... ar)
            : val(std::forward<args>(ar)...)
            , engaged(true)
        {
        }

        constexpr ~opt_storage() noexcept
        {
            if (engaged)
            {
                val.~t();
            }
        }
    };
}

export namespace std
{
    template <class t>
    class optional
    {
      public:

        using value_type = t;
        using iterator = t*;
        using const_iterator = t const*;

        constexpr optional() noexcept = default;

        constexpr optional(nullopt_t) noexcept
        {
        }

        constexpr optional(optional const& other)
            requires is_copy_constructible_v<t> && is_trivially_copy_constructible_v<t>
        = default;

        constexpr optional(optional const& other)
            requires is_copy_constructible_v<t> && (!is_trivially_copy_constructible_v<t>)
        {
            if (other.store_.engaged)
            {
                std::construct_at(std::addressof(store_.val), *other);
                store_.engaged = true;
            }
        }

        constexpr optional(optional&& other) noexcept(is_nothrow_move_constructible_v<t>)
            requires is_move_constructible_v<t> && is_trivially_move_constructible_v<t>
        = default;

        constexpr optional(optional&& other) noexcept(is_nothrow_move_constructible_v<t>)
            requires is_move_constructible_v<t> && (!is_trivially_move_constructible_v<t>)
        {
            if (other.store_.engaged)
            {
                std::construct_at(std::addressof(store_.val), std::move(*other));
                store_.engaged = true;
            }
        }

        template <class... args>
            requires is_constructible_v<t, args...>
        constexpr explicit optional(in_place_t, args&&... ar)
            : store_(in_place, std::forward<args>(ar)...)
        {
        }

        template <class u = t>
            requires (!is_same_v<remove_cvref_t<u>, optional>)
                && (!is_same_v<remove_cvref_t<u>, in_place_t>)
                && (!is_same_v<remove_cvref_t<u>, nullopt_t>)
                && is_constructible_v<t, u>
        constexpr explicit(!is_convertible_v<u, t>) optional(u&& val)
            : store_(in_place, std::forward<u>(val))
        {
        }

        constexpr ~optional() noexcept = default;

        constexpr auto operator=(nullopt_t) noexcept -> optional&
        {
            reset();
            return *this;
        }

        constexpr auto operator=(optional const& other) -> optional&
            requires is_copy_constructible_v<t> && is_copy_assignable_v<t>
        {
            if (this != &other)
            {
                if (other.store_.engaged)
                {
                    assign_val(*other);
                }
                else
                {
                    reset();
                }
            }
            return *this;
        }

        constexpr auto operator=(optional&& other) noexcept(
            is_nothrow_move_constructible_v<t> && is_nothrow_move_assignable_v<t>
        ) -> optional&
            requires is_move_constructible_v<t> && is_move_assignable_v<t>
        {
            if (this != &other)
            {
                if (other.store_.engaged)
                {
                    assign_val(std::move(*other));
                }
                else
                {
                    reset();
                }
            }
            return *this;
        }

        template <class u = t>
            requires (!is_same_v<remove_cvref_t<u>, optional>)
                && (!is_same_v<remove_cvref_t<u>, nullopt_t>)
                && is_constructible_v<t, u>
                && is_assignable_v<t&, u>
        constexpr auto operator=(u&& val) -> optional&
        {
            assign_val(std::forward<u>(val));
            return *this;
        }

        template <class... args>
            requires is_constructible_v<t, args...>
        constexpr auto emplace(args&&... ar) -> t&
        {
            reset();
            std::construct_at(std::addressof(store_.val), std::forward<args>(ar)...);
            store_.engaged = true;
            return store_.val;
        }

        constexpr auto reset() noexcept -> void
        {
            if (store_.engaged)
            {
                std::destroy_at(std::addressof(store_.val));
                store_.engaged = false;
            }
        }

        constexpr auto swap(optional& other) noexcept(
            is_nothrow_move_constructible_v<t> && is_nothrow_swappable_v<t>
        ) -> void
        {
            if (store_.engaged && other.store_.engaged)
            {
                using std::swap;
                swap(store_.val, other.store_.val);
            }
            else if (store_.engaged)
            {
                other.emplace(std::move(store_.val));
                reset();
            }
            else if (other.store_.engaged)
            {
                emplace(std::move(other.store_.val));
                other.reset();
            }
        }

        [[nodiscard]] constexpr auto has_value() const noexcept -> bool
        {
            return store_.engaged;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return store_.engaged;
        }

        [[nodiscard]] constexpr auto begin() noexcept -> iterator
        {
            return store_.engaged ? std::addressof(store_.val) : nullptr;
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator
        {
            return store_.engaged ? std::addressof(store_.val) : nullptr;
        }

        [[nodiscard]] constexpr auto end() noexcept -> iterator
        {
            return store_.engaged ? (std::addressof(store_.val) + 1) : nullptr;
        }

        [[nodiscard]] constexpr auto end() const noexcept -> const_iterator
        {
            return store_.engaged ? (std::addressof(store_.val) + 1) : nullptr;
        }

        [[nodiscard]] constexpr auto operator->() noexcept -> t*
        {
            return std::addressof(store_.val);
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> t const*
        {
            return std::addressof(store_.val);
        }

        [[nodiscard]] constexpr auto operator*() & noexcept -> t&
        {
            return store_.val;
        }

        [[nodiscard]] constexpr auto operator*() const& noexcept -> t const&
        {
            return store_.val;
        }

        [[nodiscard]] constexpr auto operator*() && noexcept -> t&&
        {
            return std::move(store_.val);
        }

        [[nodiscard]] constexpr auto operator*() const&& noexcept -> t const&&
        {
            return std::move(store_.val);
        }

        [[nodiscard]] constexpr auto value() & -> t&
        {
            if (!store_.engaged)
            {
                std::throw_exception(bad_optional_access());
            }
            return store_.val;
        }

        [[nodiscard]] constexpr auto value() const& -> t const&
        {
            if (!store_.engaged)
            {
                std::throw_exception(bad_optional_access());
            }
            return store_.val;
        }

        [[nodiscard]] constexpr auto value() && -> t&&
        {
            if (!store_.engaged)
            {
                std::throw_exception(bad_optional_access());
            }
            return std::move(store_.val);
        }

        template <class u>
        [[nodiscard]] constexpr auto value_or(u&& fallback) const& -> t
        {
            return store_.engaged ? store_.val : static_cast<t>(std::forward<u>(fallback));
        }

        template <class u>
        [[nodiscard]] constexpr auto value_or(u&& fallback) && -> t
        {
            return store_.engaged ? std::move(store_.val) : static_cast<t>(std::forward<u>(fallback));
        }

        template <class fn>
        constexpr auto and_then(fn&& f) &
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t&>>;
            if (store_.engaged)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), store_.val);
            }
            return ret_t();
        }

        template <class fn>
        constexpr auto and_then(fn&& f) const&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t const&>>;
            if (store_.engaged)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), store_.val);
            }
            return ret_t();
        }

        template <class fn>
        constexpr auto and_then(fn&& f) &&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t&&>>;
            if (store_.engaged)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(store_.val));
            }
            return ret_t();
        }

        template <class fn>
        constexpr auto transform(fn&& f) &
        {
            using res_t = remove_cv_t<invoke_result_t<fn, t&>>;
            if (store_.engaged)
            {
                return optional<res_t>(luna::traits_detail::invoke_impl(std::forward<fn>(f), store_.val));
            }
            return optional<res_t>();
        }

        template <class fn>
        constexpr auto transform(fn&& f) const&
        {
            using res_t = remove_cv_t<invoke_result_t<fn, t const&>>;
            if (store_.engaged)
            {
                return optional<res_t>(luna::traits_detail::invoke_impl(std::forward<fn>(f), store_.val));
            }
            return optional<res_t>();
        }

        template <class fn>
        constexpr auto transform(fn&& f) &&
        {
            using res_t = remove_cv_t<invoke_result_t<fn, t&&>>;
            if (store_.engaged)
            {
                return optional<res_t>(
                    luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(store_.val))
                );
            }
            return optional<res_t>();
        }

        template <class fn>
        constexpr auto or_else(fn&& f) const& -> optional
        {
            if (store_.engaged)
            {
                return *this;
            }
            return luna::traits_detail::invoke_impl(std::forward<fn>(f));
        }

        template <class fn>
        constexpr auto or_else(fn&& f) && -> optional
        {
            if (store_.engaged)
            {
                return std::move(*this);
            }
            return luna::traits_detail::invoke_impl(std::forward<fn>(f));
        }

      private:

        template <class v>
        constexpr auto assign_val(v&& val) -> void
        {
            if (store_.engaged)
            {
                store_.val = std::forward<v>(val);
            }
            else
            {
                std::construct_at(std::addressof(store_.val), std::forward<v>(val));
                store_.engaged = true;
            }
        }

        luna::vocab_detail::opt_storage<t> store_;
    };

    template <class t>
    class optional<t&>
    {
      public:

        using value_type = t&;
        using iterator = t*;
        using const_iterator = t*;

        constexpr optional() noexcept = default;
        constexpr optional(nullopt_t) noexcept
        {
        }

        constexpr optional(optional const&) noexcept = default;
        constexpr optional(optional&&) noexcept = default;
        constexpr auto operator=(optional const&) noexcept -> optional& = default;
        constexpr auto operator=(optional&&) noexcept -> optional& = default;
        constexpr ~optional() noexcept = default;

        template <class u>
            requires is_convertible_v<u&, t&>
        constexpr optional(u& ref) noexcept
            : ptr_(std::addressof(ref))
        {
        }

        template <class u>
            requires is_convertible_v<u&, t&>
        constexpr explicit optional(in_place_t, u& ref) noexcept
            : ptr_(std::addressof(ref))
        {
        }

        constexpr auto operator=(nullopt_t) noexcept -> optional&
        {
            ptr_ = nullptr;
            return *this;
        }

        template <class u>
            requires is_convertible_v<u&, t&>
        constexpr auto operator=(u& ref) noexcept -> optional&
        {
            ptr_ = std::addressof(ref);
            return *this;
        }

        template <class u>
            requires is_convertible_v<u&, t&>
        constexpr auto emplace(u& ref) noexcept -> t&
        {
            ptr_ = std::addressof(ref);
            return *ptr_;
        }

        constexpr auto reset() noexcept -> void
        {
            ptr_ = nullptr;
        }

        constexpr auto swap(optional& other) noexcept -> void
        {
            std::swap(ptr_, other.ptr_);
        }

        [[nodiscard]] constexpr auto has_value() const noexcept -> bool
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> iterator
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto end() const noexcept -> iterator
        {
            return ptr_ != nullptr ? (ptr_ + 1) : nullptr;
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> t*
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto operator*() const noexcept -> t&
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto value() const -> t&
        {
            if (ptr_ == nullptr)
            {
                std::throw_exception(bad_optional_access());
            }
            return *ptr_;
        }

        template <class u>
        [[nodiscard]] constexpr auto value_or(u&& fallback) const -> remove_cv_t<t>
        {
            return ptr_ != nullptr ? *ptr_ : static_cast<remove_cv_t<t>>(std::forward<u>(fallback));
        }

        template <class fn>
        constexpr auto and_then(fn&& f) const
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t&>>;
            if (ptr_ != nullptr)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), *ptr_);
            }
            return ret_t();
        }

        template <class fn>
        constexpr auto transform(fn&& f) const
        {
            using raw_t = invoke_result_t<fn, t&>;
            if constexpr (is_lvalue_reference_v<raw_t>)
            {
                using ref_t = optional<raw_t>;
                if (ptr_ != nullptr)
                {
                    return ref_t(luna::traits_detail::invoke_impl(std::forward<fn>(f), *ptr_));
                }
                return ref_t();
            }
            else
            {
                using val_t = optional<remove_cv_t<raw_t>>;
                if (ptr_ != nullptr)
                {
                    return val_t(luna::traits_detail::invoke_impl(std::forward<fn>(f), *ptr_));
                }
                return val_t();
            }
        }

        template <class fn>
        constexpr auto or_else(fn&& f) const -> optional
        {
            if (ptr_ != nullptr)
            {
                return *this;
            }
            return luna::traits_detail::invoke_impl(std::forward<fn>(f));
        }

      private:

        t* ptr_ = nullptr;
    };

    template <class t>
    optional(t) -> optional<t>;

    template <class t>
    [[nodiscard]] constexpr auto make_optional(t&& v) -> optional<decay_t<t>>
    {
        return optional<decay_t<t>>(std::forward<t>(v));
    }

    template <class t, class... args>
    [[nodiscard]] constexpr auto make_optional(args&&... ar) -> optional<t>
    {
        return optional<t>(in_place, std::forward<args>(ar)...);
    }

    template <class t>
    constexpr auto swap(optional<t>& a, optional<t>& b) noexcept(noexcept(a.swap(b))) -> void
    {
        a.swap(b);
    }

    template <class t, class u>
    [[nodiscard]] constexpr auto operator==(optional<t> const& a, optional<u> const& b) -> bool
    {
        if (a.has_value() != b.has_value())
        {
            return false;
        }
        return !a.has_value() || (*a == *b);
    }

    template <class t>
    [[nodiscard]] constexpr auto operator==(optional<t> const& a, nullopt_t) noexcept -> bool
    {
        return !a.has_value();
    }

    template <class t, class u>
        requires (!is_same_v<remove_cvref_t<u>, optional<t>>) && (!is_same_v<remove_cvref_t<u>, nullopt_t>)
    [[nodiscard]] constexpr auto operator==(optional<t> const& a, u const& b) -> bool
    {
        return a.has_value() && (*a == b);
    }

    template <class t, class u>
    [[nodiscard]] constexpr auto operator<=>(optional<t> const& a, optional<u> const& b)
    {
        if (a.has_value() && b.has_value())
        {
            return *a <=> *b;
        }
        return a.has_value() <=> b.has_value();
    }

    template <class t>
    [[nodiscard]] constexpr auto operator<=>(optional<t> const& a, nullopt_t) noexcept -> strong_ordering
    {
        return a.has_value() <=> false;
    }

    template <class t, class u>
        requires (!is_same_v<remove_cvref_t<u>, optional<t>>) && (!is_same_v<remove_cvref_t<u>, nullopt_t>)
    [[nodiscard]] constexpr auto operator<=>(optional<t> const& a, u const& b)
    {
        return a.has_value() ? (*a <=> b) : strong_ordering::less;
    }
}

export namespace std
{
    struct monostate
    {
        [[nodiscard]] constexpr auto operator==(monostate) const noexcept -> bool
        {
            return true;
        }

        [[nodiscard]] constexpr auto operator<=>(monostate) const noexcept -> strong_ordering
        {
            return strong_ordering::equal;
        }
    };

    class bad_variant_access : public exception
    {
      public:

        constexpr bad_variant_access() noexcept = default;

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_variant_access";
        }
    };

    inline constexpr size_t variant_npos = ~size_t(0);

    template <class... types>
    class variant;

    template <class t>
    struct variant_size;

    template <class t>
    struct variant_size<t const> : variant_size<t>
    {
    };

    template <class... types>
    struct variant_size<variant<types...>> : integral_constant<size_t, sizeof...(types)>
    {
    };

    template <class t>
    inline constexpr size_t variant_size_v = variant_size<t>::value;

    template <size_t i, class t>
    struct variant_alternative;

    template <size_t i, class t>
    struct variant_alternative<i, t const>
    {
        using type = add_const_t<typename variant_alternative<i, t>::type>;
    };

    template <size_t i, class... types>
    struct variant_alternative<i, variant<types...>>
    {
        using type = typename luna::vocab_detail::nth_type<i, types...>::type;
    };

    template <size_t i, class t>
    using variant_alternative_t = typename variant_alternative<i, t>::type;
}

namespace luna::vocab_detail
{
    template <class u, std::size_t i, class... types>
    [[nodiscard]] constexpr auto find_var_conv_idx() noexcept -> std::size_t
    {
        constexpr std::size_t exact = find_type_idx<std::remove_cvref_t<u>, 0, types...>();
        if constexpr (exact != ~std::size_t(0))
        {
            return exact;
        }
        else if constexpr (i == sizeof...(types))
        {
            return ~std::size_t(0);
        }
        else if constexpr (std::is_constructible_v<typename nth_type<i, types...>::type, u>)
        {
            return i;
        }
        else
        {
            return find_var_conv_idx<u, i + 1, types...>();
        }
    }
}

export namespace std
{
    template <class... types>
    class variant
    {
        static_assert(sizeof...(types) > 0, "variant requires at least one alternative");

        using index_storage_t = conditional_t<(sizeof...(types) <= 255), uint8_t, uint16_t>;
        static constexpr index_storage_t k_npos_raw = static_cast<index_storage_t>(-1);
        static constexpr size_t k_storage_size = luna::vocab_detail::max_val<sizeof(types)...>();
        static constexpr size_t k_storage_align = luna::vocab_detail::max_val<alignof(types)...>();

        template <size_t i, class... u_types>
        friend constexpr add_pointer_t<variant_alternative_t<i, variant<u_types...>>> get_if(
            variant<u_types...>* v
        ) noexcept;
        template <size_t i, class... u_types>
        friend constexpr add_pointer_t<variant_alternative_t<i, variant<u_types...>> const> get_if(
            variant<u_types...> const* v
        ) noexcept;

      public:

        constexpr variant()
            requires is_default_constructible_v<typename luna::vocab_detail::nth_type<0, types...>::type>
        {
            init_storage();
            using t0 = typename luna::vocab_detail::nth_type<0, types...>::type;
            std::construct_at(reinterpret_cast<t0*>(storage_));
            index_ = 0;
        }

        constexpr variant(variant const& other)
        {
            init_storage();
            copy_from(other, index_sequence_for<types...>());
        }

        constexpr variant(variant&& other) noexcept(
            (is_nothrow_move_constructible_v<types> && ...)
        )
        {
            init_storage();
            move_from(std::move(other), index_sequence_for<types...>());
        }

        template <
            class u,
            size_t idx = luna::vocab_detail::find_var_conv_idx<u, 0, types...>()
        >
            requires (!is_same_v<remove_cvref_t<u>, variant>)
                && (idx != variant_npos)
        constexpr variant(u&& val)
        {
            init_storage();
            using alt_t = typename luna::vocab_detail::nth_type<idx, types...>::type;
            std::construct_at(reinterpret_cast<alt_t*>(storage_), std::forward<u>(val));
            index_ = static_cast<index_storage_t>(idx);
        }

        template <size_t i, class... args>
            requires (i < sizeof...(types))
        constexpr explicit variant(in_place_index_t<i>, args&&... ar)
        {
            init_storage();
            using alt_t = typename luna::vocab_detail::nth_type<i, types...>::type;
            std::construct_at(reinterpret_cast<alt_t*>(storage_), std::forward<args>(ar)...);
            index_ = static_cast<index_storage_t>(i);
        }

        template <
            class t,
            class... args,
            size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>()
        >
            requires (idx != variant_npos)
        constexpr explicit variant(in_place_type_t<t>, args&&... ar)
        {
            init_storage();
            std::construct_at(reinterpret_cast<t*>(storage_), std::forward<args>(ar)...);
            index_ = static_cast<index_storage_t>(idx);
        }

        constexpr ~variant() noexcept
        {
            destroy_active(index_sequence_for<types...>());
        }

        constexpr auto operator=(variant const& other) -> variant&
        {
            if (this != &other)
            {
                destroy_active(index_sequence_for<types...>());
                copy_from(other, index_sequence_for<types...>());
            }
            return *this;
        }

        constexpr auto operator=(variant&& other) noexcept(
            (is_nothrow_move_constructible_v<types> && ...)
            && (is_nothrow_move_assignable_v<types> && ...)
        ) -> variant&
        {
            if (this != &other)
            {
                destroy_active(index_sequence_for<types...>());
                move_from(std::move(other), index_sequence_for<types...>());
            }
            return *this;
        }

        template <
            class u,
            size_t idx = luna::vocab_detail::find_var_conv_idx<u, 0, types...>()
        >
            requires (!is_same_v<remove_cvref_t<u>, variant>) && (idx != variant_npos)
        constexpr auto operator=(u&& val) -> variant&
        {
            emplace<idx>(std::forward<u>(val));
            return *this;
        }

        template <size_t i, class... args>
            requires (i < sizeof...(types))
        constexpr auto emplace(args&&... ar) -> variant_alternative_t<i, variant>&
        {
            using alt_t = variant_alternative_t<i, variant>;
            destroy_active(index_sequence_for<types...>());
            alt_t* p = std::construct_at(reinterpret_cast<alt_t*>(storage_), std::forward<args>(ar)...);
            index_ = static_cast<index_storage_t>(i);
            return *p;
        }

        template <
            class t,
            class... args,
            size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>()
        >
            requires (idx != variant_npos)
        constexpr auto emplace(args&&... ar) -> t&
        {
            return emplace<idx>(std::forward<args>(ar)...);
        }

        [[nodiscard]] constexpr auto index() const noexcept -> size_t
        {
            return index_ == k_npos_raw ? variant_npos : static_cast<size_t>(index_);
        }

        [[nodiscard]] constexpr auto valueless_by_exception() const noexcept -> bool
        {
            return index_ == k_npos_raw;
        }

        constexpr auto swap(variant& other) noexcept -> void
        {
            if (this == &other)
            {
                return;
            }
            variant tmp(std::move(*this));
            *this = std::move(other);
            other = std::move(tmp);
        }

      private:

        constexpr auto init_storage() noexcept -> void
        {
            for (size_t i = 0; i < k_storage_size; ++i)
            {
                storage_[i] = 0;
            }
        }

        template <size_t... is>
        constexpr auto destroy_active(index_sequence<is...>) noexcept -> void
        {
            if (index_ != k_npos_raw)
            {
                ((index_ == is
                    ? (std::destroy_at(
                        reinterpret_cast<variant_alternative_t<is, variant>*>(storage_)
                    ), 0)
                    : 0), ...);
                index_ = k_npos_raw;
            }
        }

        template <size_t... is>
        constexpr auto copy_from(variant const& other, index_sequence<is...>) -> void
        {
            if (other.index_ != k_npos_raw)
            {
                ((other.index_ == is
                    ? (std::construct_at(
                        reinterpret_cast<variant_alternative_t<is, variant>*>(storage_),
                        *reinterpret_cast<variant_alternative_t<is, variant> const*>(other.storage_)
                    ), 0)
                    : 0), ...);
                index_ = other.index_;
            }
        }

        template <size_t... is>
        constexpr auto move_from(variant&& other, index_sequence<is...>) noexcept -> void
        {
            if (other.index_ != k_npos_raw)
            {
                ((other.index_ == is
                    ? (std::construct_at(
                        reinterpret_cast<variant_alternative_t<is, variant>*>(storage_),
                        std::move(*reinterpret_cast<variant_alternative_t<is, variant>*>(other.storage_))
                    ), 0)
                    : 0), ...);
                index_ = other.index_;
            }
        }

        alignas(k_storage_align) unsigned char storage_[k_storage_size];
        index_storage_t index_ = k_npos_raw;
    };

    template <class t, class... types>
    [[nodiscard]] constexpr auto holds_alternative(variant<types...> const& v) noexcept -> bool
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return v.index() == idx;
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get_if(variant<types...>* v) noexcept
        -> add_pointer_t<variant_alternative_t<i, variant<types...>>>
    {
        using alt_t = variant_alternative_t<i, variant<types...>>;
        return (v != nullptr && v->index() == i)
            ? std::launder(reinterpret_cast<alt_t*>(v->storage_))
            : nullptr;
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get_if(variant<types...> const* v) noexcept
        -> add_pointer_t<variant_alternative_t<i, variant<types...>> const>
    {
        using alt_t = variant_alternative_t<i, variant<types...>>;
        return (v != nullptr && v->index() == i)
            ? std::launder(reinterpret_cast<alt_t const*>(v->storage_))
            : nullptr;
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get_if(variant<types...>* v) noexcept -> t*
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return std::get_if<idx>(v);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get_if(variant<types...> const* v) noexcept -> t const*
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return std::get_if<idx>(v);
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(variant<types...>& v) -> variant_alternative_t<i, variant<types...>>&
    {
        auto* p = std::get_if<i>(&v);
        if (p == nullptr)
        {
            std::throw_exception(bad_variant_access());
        }
        return *p;
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(variant<types...> const& v)
        -> variant_alternative_t<i, variant<types...>> const&
    {
        auto const* p = std::get_if<i>(&v);
        if (p == nullptr)
        {
            std::throw_exception(bad_variant_access());
        }
        return *p;
    }

    template <size_t i, class... types>
    [[nodiscard]] constexpr auto get(variant<types...>&& v) -> variant_alternative_t<i, variant<types...>>&&
    {
        auto* p = std::get_if<i>(&v);
        if (p == nullptr)
        {
            std::throw_exception(bad_variant_access());
        }
        return std::move(*p);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(variant<types...>& v) -> t&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return std::get<idx>(v);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(variant<types...> const& v) -> t const&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return std::get<idx>(v);
    }

    template <class t, class... types>
    [[nodiscard]] constexpr auto get(variant<types...>&& v) -> t&&
    {
        constexpr size_t idx = luna::vocab_detail::find_type_idx<t, 0, types...>();
        static_assert(idx != variant_npos, "type not in variant");
        return std::get<idx>(std::move(v));
    }

    template <class... types>
    constexpr auto swap(variant<types...>& a, variant<types...>& b) noexcept -> void
    {
        a.swap(b);
    }
}

namespace luna::vocab_detail
{
    template <std::size_t i, std::size_t n, class visitor_t, class var_t>
    constexpr auto visit_one_impl(visitor_t&& vis, var_t&& v) -> decltype(auto)
    {
        if constexpr (i + 1 == n)
        {
            return luna::traits_detail::invoke_impl(
                std::forward<visitor_t>(vis),
                std::get<i>(std::forward<var_t>(v))
            );
        }
        else
        {
            if (v.index() == i)
            {
                return luna::traits_detail::invoke_impl(
                    std::forward<visitor_t>(vis),
                    std::get<i>(std::forward<var_t>(v))
                );
            }
            return visit_one_impl<i + 1, n>(
                std::forward<visitor_t>(vis),
                std::forward<var_t>(v)
            );
        }
    }

    template <class visitor_t, class var0_t, class... rest_vars>
    constexpr auto visit_multi_apply(visitor_t&& vis, var0_t&& v0, rest_vars&&... rest) -> decltype(auto);

    template <class visitor_t, class var0_t, class... rest_vars>
    struct visit_multi_helper
    {
        visitor_t vis;
        std::tuple<rest_vars&&...> rest;

        constexpr visit_multi_helper(visitor_t v, std::tuple<rest_vars&&...> r) noexcept
            : vis(std::forward<visitor_t>(v))
            , rest(std::move(r))
        {
        }

        template <class alt_t>
        constexpr auto operator()(alt_t&& val) -> decltype(auto)
        {
            return dispatch(
                std::forward<alt_t>(val),
                std::make_index_sequence<sizeof...(rest_vars)>()
            );
        }

        template <class alt_t, std::size_t... is>
        constexpr auto dispatch(alt_t&& val, std::index_sequence<is...>) -> decltype(auto)
        {
            auto inner = [&](auto&&... inner_args) -> decltype(auto)
            {
                return luna::traits_detail::invoke_impl(
                    std::forward<visitor_t>(vis),
                    std::forward<alt_t>(val),
                    std::forward<decltype(inner_args)>(inner_args)...
                );
            };
            if constexpr (sizeof...(rest_vars) == 0)
            {
                return luna::traits_detail::invoke_impl(
                    std::forward<visitor_t>(vis),
                    std::forward<alt_t>(val)
                );
            }
            else
            {
                return visit_multi_apply(
                    inner,
                    std::get<is>(std::move(rest))...
                );
            }
        }
    };

    template <class visitor_t, class var0_t, class... rest_vars>
    constexpr auto visit_multi_apply(visitor_t&& vis, var0_t&& v0, rest_vars&&... rest) -> decltype(auto)
    {
        if (v0.valueless_by_exception())
        {
            std::throw_exception(std::bad_variant_access());
        }
        constexpr std::size_t n = std::variant_size_v<std::remove_cvref_t<var0_t>>;
        if constexpr (sizeof...(rest_vars) == 0)
        {
            return visit_one_impl<0, n>(std::forward<visitor_t>(vis), std::forward<var0_t>(v0));
        }
        else
        {
            visit_multi_helper<visitor_t&&, var0_t, rest_vars...> helper(
                std::forward<visitor_t>(vis),
                std::forward_as_tuple(std::forward<rest_vars>(rest)...)
            );
            return visit_one_impl<0, n>(helper, std::forward<var0_t>(v0));
        }
    }

    template <std::size_t i, std::size_t n, class... types>
    [[nodiscard]] constexpr auto var_eq_impl(
        std::variant<types...> const& a,
        std::variant<types...> const& b
    ) -> bool
    {
        if constexpr (i == n)
        {
            return false;
        }
        else
        {
            if (a.index() == i)
            {
                return std::get<i>(a) == std::get<i>(b);
            }
            return var_eq_impl<i + 1, n>(a, b);
        }
    }

    template <std::size_t i, std::size_t n, class... types>
    [[nodiscard]] constexpr auto var_cmp_impl(
        std::variant<types...> const& a,
        std::variant<types...> const& b
    ) -> partial_ordering
    {
        if constexpr (i == n)
        {
            return partial_ordering::equivalent;
        }
        else
        {
            if (a.index() == i)
            {
                return std::synth_three_way(std::get<i>(a), std::get<i>(b));
            }
            return var_cmp_impl<i + 1, n>(a, b);
        }
    }
}

export namespace std
{
    template <class visitor_t, class... vars>
        requires (sizeof...(vars) > 0)
    constexpr auto visit(visitor_t&& vis, vars&&... vs) -> decltype(auto)
    {
        return luna::vocab_detail::visit_multi_apply(
            std::forward<visitor_t>(vis),
            std::forward<vars>(vs)...
        );
    }

    template <class r, class visitor_t, class... vars>
        requires (sizeof...(vars) > 0)
    constexpr auto visit(visitor_t&& vis, vars&&... vs) -> r
    {
        if constexpr (is_void_v<r>)
        {
            luna::vocab_detail::visit_multi_apply(
                std::forward<visitor_t>(vis),
                std::forward<vars>(vs)...
            );
        }
        else
        {
            return static_cast<r>(
                luna::vocab_detail::visit_multi_apply(
                    std::forward<visitor_t>(vis),
                    std::forward<vars>(vs)...
                )
            );
        }
    }

    template <class... types>
    [[nodiscard]] constexpr auto operator==(
        variant<types...> const& a,
        variant<types...> const& b
    ) -> bool
    {
        if (a.index() != b.index())
        {
            return false;
        }
        if (a.valueless_by_exception())
        {
            return true;
        }
        return luna::vocab_detail::var_eq_impl<0, sizeof...(types)>(a, b);
    }

    template <class... types>
    [[nodiscard]] constexpr auto operator<=>(
        variant<types...> const& a,
        variant<types...> const& b
    ) -> partial_ordering
    {
        if (a.valueless_by_exception() && b.valueless_by_exception())
        {
            return partial_ordering::equivalent;
        }
        if (a.valueless_by_exception())
        {
            return partial_ordering::less;
        }
        if (b.valueless_by_exception())
        {
            return partial_ordering::greater;
        }
        if (a.index() != b.index())
        {
            return a.index() < b.index() ? partial_ordering::less : partial_ordering::greater;
        }
        return luna::vocab_detail::var_cmp_impl<0, sizeof...(types)>(a, b);
    }
}

export namespace std
{
    struct unexpect_t
    {
        explicit constexpr unexpect_t() = default;
    };

    inline constexpr unexpect_t unexpect = unexpect_t();

    template <class e>
    class unexpected
    {
      public:

        constexpr unexpected(unexpected const&) = default;
        constexpr unexpected(unexpected&&) = default;

        template <class err = e>
            requires (!is_same_v<remove_cvref_t<err>, unexpected>)
                && (!is_same_v<remove_cvref_t<err>, in_place_t>)
                && is_constructible_v<e, err>
        constexpr explicit unexpected(err&& er)
            : err_(std::forward<err>(er))
        {
        }

        template <class... args>
            requires is_constructible_v<e, args...>
        constexpr explicit unexpected(in_place_t, args&&... ar)
            : err_(std::forward<args>(ar)...)
        {
        }

        constexpr auto operator=(unexpected const&) -> unexpected& = default;
        constexpr auto operator=(unexpected&&) -> unexpected& = default;

        [[nodiscard]] constexpr auto error() const& noexcept -> e const&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() & noexcept -> e&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() const&& noexcept -> e const&&
        {
            return std::move(err_);
        }

        [[nodiscard]] constexpr auto error() && noexcept -> e&&
        {
            return std::move(err_);
        }

        constexpr auto swap(unexpected& other) noexcept(is_nothrow_swappable_v<e>) -> void
        {
            using std::swap;
            swap(err_, other.err_);
        }

        template <class e2>
        [[nodiscard]] friend constexpr bool operator==(
            unexpected const& a,
            unexpected<e2> const& b
        )
        {
            return a.error() == b.error();
        }

      private:

        e err_;
    };

    template <class e>
    unexpected(e) -> unexpected<e>;

    template <class e>
    constexpr auto swap(unexpected<e>& a, unexpected<e>& b) noexcept(noexcept(a.swap(b))) -> void
    {
        a.swap(b);
    }

    template <class e>
    class bad_expected_access;

    template <>
    class bad_expected_access<void> : public exception
    {
      public:

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_expected_access";
        }

      protected:

        bad_expected_access() noexcept = default;
        bad_expected_access(bad_expected_access const&) = default;
        bad_expected_access(bad_expected_access&&) = default;
        auto operator=(bad_expected_access const&) -> bad_expected_access& = default;
        auto operator=(bad_expected_access&&) -> bad_expected_access& = default;
        ~bad_expected_access() = default;
    };

    template <class e>
    class bad_expected_access : public bad_expected_access<void>
    {
      public:

        explicit bad_expected_access(e err)
            : err_(std::move(err))
        {
        }

        [[nodiscard]] auto error() & noexcept -> e&
        {
            return err_;
        }

        [[nodiscard]] auto error() const& noexcept -> e const&
        {
            return err_;
        }

        [[nodiscard]] auto error() && noexcept -> e&&
        {
            return std::move(err_);
        }

        [[nodiscard]] auto error() const&& noexcept -> e const&&
        {
            return std::move(err_);
        }

      private:

        e err_;
    };

    template <class t, class e>
    class expected
    {
      public:

        using value_type = t;
        using error_type = e;
        using unexpected_type = unexpected<e>;

        template <class u>
        using rebind = expected<u, e>;

        constexpr expected()
            requires is_default_constructible_v<t>
            : val_()
            , ok_(true)
        {
        }

        constexpr expected(expected const& other)
            : ok_(other.ok_)
        {
            if (ok_)
            {
                std::construct_at(std::addressof(val_), other.val_);
            }
            else
            {
                std::construct_at(std::addressof(err_), other.err_);
            }
        }

        constexpr expected(expected&& other) noexcept(
            is_nothrow_move_constructible_v<t> && is_nothrow_move_constructible_v<e>
        )
            : ok_(other.ok_)
        {
            if (ok_)
            {
                std::construct_at(std::addressof(val_), std::move(other.val_));
            }
            else
            {
                std::construct_at(std::addressof(err_), std::move(other.err_));
            }
        }

        template <class u = t>
            requires (!is_same_v<remove_cvref_t<u>, expected>)
                && (!is_same_v<remove_cvref_t<u>, in_place_t>)
                && (!is_same_v<remove_cvref_t<u>, unexpect_t>)
                && is_constructible_v<t, u>
        constexpr explicit(!is_convertible_v<u, t>) expected(u&& v)
            : val_(std::forward<u>(v))
            , ok_(true)
        {
        }

        template <class g>
            requires is_constructible_v<e, g const&>
        constexpr explicit(!is_convertible_v<g const&, e>) expected(unexpected<g> const& u)
            : err_(u.error())
            , ok_(false)
        {
        }

        template <class g>
            requires is_constructible_v<e, g>
        constexpr explicit(!is_convertible_v<g, e>) expected(unexpected<g>&& u)
            : err_(std::move(u.error()))
            , ok_(false)
        {
        }

        template <class... args>
            requires is_constructible_v<t, args...>
        constexpr explicit expected(in_place_t, args&&... ar)
            : val_(std::forward<args>(ar)...)
            , ok_(true)
        {
        }

        template <class... args>
            requires is_constructible_v<e, args...>
        constexpr explicit expected(unexpect_t, args&&... ar)
            : err_(std::forward<args>(ar)...)
            , ok_(false)
        {
        }

        constexpr ~expected() noexcept
        {
            if (ok_)
            {
                std::destroy_at(std::addressof(val_));
            }
            else
            {
                std::destroy_at(std::addressof(err_));
            }
        }

        constexpr auto operator=(expected const& other) -> expected&
        {
            if (this != &other)
            {
                if (ok_ && other.ok_)
                {
                    val_ = other.val_;
                }
                else if (!ok_ && !other.ok_)
                {
                    err_ = other.err_;
                }
                else if (other.ok_)
                {
                    std::destroy_at(std::addressof(err_));
                    std::construct_at(std::addressof(val_), other.val_);
                    ok_ = true;
                }
                else
                {
                    std::destroy_at(std::addressof(val_));
                    std::construct_at(std::addressof(err_), other.err_);
                    ok_ = false;
                }
            }
            return *this;
        }

        constexpr auto operator=(expected&& other) noexcept -> expected&
        {
            if (this != &other)
            {
                if (ok_ && other.ok_)
                {
                    val_ = std::move(other.val_);
                }
                else if (!ok_ && !other.ok_)
                {
                    err_ = std::move(other.err_);
                }
                else if (other.ok_)
                {
                    std::destroy_at(std::addressof(err_));
                    std::construct_at(std::addressof(val_), std::move(other.val_));
                    ok_ = true;
                }
                else
                {
                    std::destroy_at(std::addressof(val_));
                    std::construct_at(std::addressof(err_), std::move(other.err_));
                    ok_ = false;
                }
            }
            return *this;
        }

        template <class u = t>
            requires (!is_same_v<remove_cvref_t<u>, expected>) && is_constructible_v<t, u>
        constexpr auto operator=(u&& v) -> expected&
        {
            if (ok_)
            {
                val_ = std::forward<u>(v);
            }
            else
            {
                std::destroy_at(std::addressof(err_));
                std::construct_at(std::addressof(val_), std::forward<u>(v));
                ok_ = true;
            }
            return *this;
        }

        template <class g>
        constexpr auto operator=(unexpected<g> const& u) -> expected&
        {
            if (!ok_)
            {
                err_ = u.error();
            }
            else
            {
                std::destroy_at(std::addressof(val_));
                std::construct_at(std::addressof(err_), u.error());
                ok_ = false;
            }
            return *this;
        }

        template <class g>
        constexpr auto operator=(unexpected<g>&& u) -> expected&
        {
            if (!ok_)
            {
                err_ = std::move(u.error());
            }
            else
            {
                std::destroy_at(std::addressof(val_));
                std::construct_at(std::addressof(err_), std::move(u.error()));
                ok_ = false;
            }
            return *this;
        }

        template <class... args>
        constexpr auto emplace(args&&... ar) noexcept -> t&
        {
            if (ok_)
            {
                std::destroy_at(std::addressof(val_));
            }
            else
            {
                std::destroy_at(std::addressof(err_));
                ok_ = true;
            }
            return *std::construct_at(std::addressof(val_), std::forward<args>(ar)...);
        }

        constexpr auto swap(expected& other) noexcept -> void
        {
            if (this != &other)
            {
                expected tmp(std::move(*this));
                *this = std::move(other);
                other = std::move(tmp);
            }
        }

        [[nodiscard]] constexpr auto has_value() const noexcept -> bool
        {
            return ok_;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ok_;
        }

        [[nodiscard]] constexpr auto operator->() noexcept -> t*
        {
            return std::addressof(val_);
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> t const*
        {
            return std::addressof(val_);
        }

        [[nodiscard]] constexpr auto operator*() & noexcept -> t&
        {
            return val_;
        }

        [[nodiscard]] constexpr auto operator*() const& noexcept -> t const&
        {
            return val_;
        }

        [[nodiscard]] constexpr auto operator*() && noexcept -> t&&
        {
            return std::move(val_);
        }

        [[nodiscard]] constexpr auto operator*() const&& noexcept -> t const&&
        {
            return std::move(val_);
        }

        [[nodiscard]] constexpr auto value() & -> t&
        {
            if (!ok_)
            {
                std::throw_exception(bad_expected_access<e>(err_));
            }
            return val_;
        }

        [[nodiscard]] constexpr auto value() const& -> t const&
        {
            if (!ok_)
            {
                std::throw_exception(bad_expected_access<e>(err_));
            }
            return val_;
        }

        [[nodiscard]] constexpr auto value() && -> t&&
        {
            if (!ok_)
            {
                std::throw_exception(bad_expected_access<e>(std::move(err_)));
            }
            return std::move(val_);
        }

        [[nodiscard]] constexpr auto error() & noexcept -> e&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() const& noexcept -> e const&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() && noexcept -> e&&
        {
            return std::move(err_);
        }

        [[nodiscard]] constexpr auto error() const&& noexcept -> e const&&
        {
            return std::move(err_);
        }

        template <class u>
        [[nodiscard]] constexpr auto value_or(u&& fallback) const& -> t
        {
            return ok_ ? val_ : static_cast<t>(std::forward<u>(fallback));
        }

        template <class u>
        [[nodiscard]] constexpr auto value_or(u&& fallback) && -> t
        {
            return ok_ ? std::move(val_) : static_cast<t>(std::forward<u>(fallback));
        }

        template <class g = e>
        [[nodiscard]] constexpr auto error_or(g&& fallback) const& -> e
        {
            return ok_ ? static_cast<e>(std::forward<g>(fallback)) : err_;
        }

        template <class g = e>
        [[nodiscard]] constexpr auto error_or(g&& fallback) && -> e
        {
            return ok_ ? static_cast<e>(std::forward<g>(fallback)) : std::move(err_);
        }

        template <class fn>
        constexpr auto and_then(fn&& f) &
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t&>>;
            if (ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), val_);
            }
            return ret_t(unexpect, err_);
        }

        template <class fn>
        constexpr auto and_then(fn&& f) const&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t const&>>;
            if (ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), val_);
            }
            return ret_t(unexpect, err_);
        }

        template <class fn>
        constexpr auto and_then(fn&& f) &&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, t&&>>;
            if (ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(val_));
            }
            return ret_t(unexpect, std::move(err_));
        }

        template <class fn>
        constexpr auto or_else(fn&& f) &
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, e&>>;
            if (!ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), err_);
            }
            return ret_t(in_place, val_);
        }

        template <class fn>
        constexpr auto or_else(fn&& f) const&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, e const&>>;
            if (!ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), err_);
            }
            return ret_t(in_place, val_);
        }

        template <class fn>
        constexpr auto or_else(fn&& f) &&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, e&&>>;
            if (!ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(err_));
            }
            return ret_t(in_place, std::move(val_));
        }

        template <class fn>
        constexpr auto transform(fn&& f) &
        {
            using u = remove_cv_t<invoke_result_t<fn, t&>>;
            if (!ok_)
            {
                return expected<u, e>(unexpect, err_);
            }
            if constexpr (is_void_v<u>)
            {
                luna::traits_detail::invoke_impl(std::forward<fn>(f), val_);
                return expected<void, e>();
            }
            else
            {
                return expected<u, e>(in_place, luna::traits_detail::invoke_impl(std::forward<fn>(f), val_));
            }
        }

        template <class fn>
        constexpr auto transform(fn&& f) const&
        {
            using u = remove_cv_t<invoke_result_t<fn, t const&>>;
            if (!ok_)
            {
                return expected<u, e>(unexpect, err_);
            }
            if constexpr (is_void_v<u>)
            {
                luna::traits_detail::invoke_impl(std::forward<fn>(f), val_);
                return expected<void, e>();
            }
            else
            {
                return expected<u, e>(in_place, luna::traits_detail::invoke_impl(std::forward<fn>(f), val_));
            }
        }

        template <class fn>
        constexpr auto transform(fn&& f) &&
        {
            using u = remove_cv_t<invoke_result_t<fn, t&&>>;
            if (!ok_)
            {
                return expected<u, e>(unexpect, std::move(err_));
            }
            if constexpr (is_void_v<u>)
            {
                luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(val_));
                return expected<void, e>();
            }
            else
            {
                return expected<u, e>(
                    in_place,
                    luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(val_))
                );
            }
        }

        template <class fn>
        constexpr auto transform_error(fn&& f) &
        {
            using g = remove_cv_t<invoke_result_t<fn, e&>>;
            if (ok_)
            {
                return expected<t, g>(in_place, val_);
            }
            return expected<t, g>(unexpect, luna::traits_detail::invoke_impl(std::forward<fn>(f), err_));
        }

        template <class fn>
        constexpr auto transform_error(fn&& f) const&
        {
            using g = remove_cv_t<invoke_result_t<fn, e const&>>;
            if (ok_)
            {
                return expected<t, g>(in_place, val_);
            }
            return expected<t, g>(unexpect, luna::traits_detail::invoke_impl(std::forward<fn>(f), err_));
        }

        template <class fn>
        constexpr auto transform_error(fn&& f) &&
        {
            using g = remove_cv_t<invoke_result_t<fn, e&&>>;
            if (ok_)
            {
                return expected<t, g>(in_place, std::move(val_));
            }
            return expected<t, g>(
                unexpect,
                luna::traits_detail::invoke_impl(std::forward<fn>(f), std::move(err_))
            );
        }

      private:

        union
        {
            t val_;
            e err_;
        };
        bool ok_ = false;
    };

    template <class e>
    class expected<void, e>
    {
      public:

        using value_type = void;
        using error_type = e;
        using unexpected_type = unexpected<e>;

        template <class u>
        using rebind = expected<u, e>;

        constexpr expected() noexcept
            : dummy_(0)
            , ok_(true)
        {
        }

        constexpr explicit expected(in_place_t) noexcept
            : dummy_(0)
            , ok_(true)
        {
        }

        constexpr expected(expected const& other)
            : ok_(other.ok_)
        {
            if (!ok_)
            {
                std::construct_at(std::addressof(err_), other.err_);
            }
            else
            {
                dummy_ = 0;
            }
        }

        constexpr expected(expected&& other) noexcept
            : ok_(other.ok_)
        {
            if (!ok_)
            {
                std::construct_at(std::addressof(err_), std::move(other.err_));
            }
            else
            {
                dummy_ = 0;
            }
        }

        template <class g>
            requires is_constructible_v<e, g const&>
        constexpr explicit(!is_convertible_v<g const&, e>) expected(unexpected<g> const& u)
            : err_(u.error())
            , ok_(false)
        {
        }

        template <class g>
            requires is_constructible_v<e, g>
        constexpr explicit(!is_convertible_v<g, e>) expected(unexpected<g>&& u)
            : err_(std::move(u.error()))
            , ok_(false)
        {
        }

        template <class... args>
            requires is_constructible_v<e, args...>
        constexpr explicit expected(unexpect_t, args&&... ar)
            : err_(std::forward<args>(ar)...)
            , ok_(false)
        {
        }

        constexpr ~expected() noexcept
        {
            if (!ok_)
            {
                std::destroy_at(std::addressof(err_));
            }
        }

        constexpr auto operator=(expected const& other) -> expected&
        {
            if (this != &other)
            {
                if (!ok_ && !other.ok_)
                {
                    err_ = other.err_;
                }
                else if (other.ok_)
                {
                    if (!ok_)
                    {
                        std::destroy_at(std::addressof(err_));
                        ok_ = true;
                    }
                }
                else
                {
                    std::construct_at(std::addressof(err_), other.err_);
                    ok_ = false;
                }
            }
            return *this;
        }

        constexpr auto operator=(expected&& other) noexcept -> expected&
        {
            if (this != &other)
            {
                if (!ok_ && !other.ok_)
                {
                    err_ = std::move(other.err_);
                }
                else if (other.ok_)
                {
                    if (!ok_)
                    {
                        std::destroy_at(std::addressof(err_));
                        ok_ = true;
                    }
                }
                else
                {
                    std::construct_at(std::addressof(err_), std::move(other.err_));
                    ok_ = false;
                }
            }
            return *this;
        }

        constexpr auto emplace() noexcept -> void
        {
            if (!ok_)
            {
                std::destroy_at(std::addressof(err_));
                ok_ = true;
            }
        }

        [[nodiscard]] constexpr auto has_value() const noexcept -> bool
        {
            return ok_;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ok_;
        }

        constexpr auto operator*() const noexcept -> void
        {
        }

        constexpr auto value() const -> void
        {
            if (!ok_)
            {
                std::throw_exception(bad_expected_access<e>(err_));
            }
        }

        [[nodiscard]] constexpr auto error() & noexcept -> e&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() const& noexcept -> e const&
        {
            return err_;
        }

        [[nodiscard]] constexpr auto error() && noexcept -> e&&
        {
            return std::move(err_);
        }

        template <class fn>
        constexpr auto and_then(fn&& f) const&
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn>>;
            if (ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f));
            }
            return ret_t(unexpect, err_);
        }

        template <class fn>
        constexpr auto transform(fn&& f) const&
        {
            using u = remove_cv_t<invoke_result_t<fn>>;
            if (!ok_)
            {
                return expected<u, e>(unexpect, err_);
            }
            if constexpr (is_void_v<u>)
            {
                luna::traits_detail::invoke_impl(std::forward<fn>(f));
                return expected<void, e>();
            }
            else
            {
                return expected<u, e>(in_place, luna::traits_detail::invoke_impl(std::forward<fn>(f)));
            }
        }

        template <class fn>
        constexpr auto or_else(fn&& f) &
        {
            using ret_t = remove_cvref_t<invoke_result_t<fn, e&>>;
            if (!ok_)
            {
                return luna::traits_detail::invoke_impl(std::forward<fn>(f), err_);
            }
            return ret_t();
        }

        template <class fn>
        constexpr auto transform_error(fn&& f) const&
        {
            using g = remove_cv_t<invoke_result_t<fn, e const&>>;
            if (ok_)
            {
                return expected<void, g>();
            }
            return expected<void, g>(unexpect, luna::traits_detail::invoke_impl(std::forward<fn>(f), err_));
        }

      private:

        union
        {
            char dummy_;
            e err_;
        };
        bool ok_ = false;
    };

    template <class t1, class e1, class t2, class e2>
    [[nodiscard]] constexpr auto operator==(
        expected<t1, e1> const& a,
        expected<t2, e2> const& b
    ) -> bool
    {
        if (a.has_value() != b.has_value())
        {
            return false;
        }
        if (a.has_value())
        {
            if constexpr (is_void_v<t1> && is_void_v<t2>)
            {
                return true;
            }
            else
            {
                return *a == *b;
            }
        }
        return a.error() == b.error();
    }

    template <class t, class e, class u>
    [[nodiscard]] constexpr auto operator==(expected<t, e> const& a, u const& v) -> bool
    {
        return a.has_value() && (*a == v);
    }

    template <class t, class e, class g>
    [[nodiscard]] constexpr auto operator==(expected<t, e> const& a, unexpected<g> const& u) -> bool
    {
        return !a.has_value() && (a.error() == u.error());
    }

    template <class t, class e>
    constexpr auto swap(expected<t, e>& a, expected<t, e>& b) noexcept -> void
    {
        a.swap(b);
    }

    class bad_any_cast : public bad_cast
    {
      public:

        [[nodiscard]] constexpr auto what() const noexcept -> char const* override
        {
            return "std::bad_any_cast";
        }
    };

    class any
    {
      public:

        constexpr any() noexcept
        {
            clear_buf();
        }

        any(any const& other)
            : mgr_(other.mgr_)
        {
            clear_buf();
            if (mgr_ != nullptr)
            {
                mgr_(op_copy, this, &other, nullptr);
            }
        }

        any(any&& other) noexcept
            : mgr_(other.mgr_)
        {
            clear_buf();
            if (mgr_ != nullptr)
            {
                mgr_(op_move, this, &other, nullptr);
                other.mgr_ = nullptr;
            }
        }

        template <class val_t>
            requires (!is_same_v<remove_cvref_t<val_t>, any>)
                && is_copy_constructible_v<decay_t<val_t>>
        any(val_t&& val)
        {
            clear_buf();
            emplace<decay_t<val_t>>(std::forward<val_t>(val));
        }

        template <class val_t, class... args>
            requires is_constructible_v<decay_t<val_t>, args...>
                && is_copy_constructible_v<decay_t<val_t>>
        explicit any(in_place_type_t<val_t>, args&&... ar)
        {
            clear_buf();
            emplace<decay_t<val_t>>(std::forward<args>(ar)...);
        }

        ~any() noexcept
        {
            reset();
        }

        auto operator=(any const& other) -> any&
        {
            any(other).swap(*this);
            return *this;
        }

        auto operator=(any&& other) noexcept -> any&
        {
            any(std::move(other)).swap(*this);
            return *this;
        }

        template <class val_t>
            requires (!is_same_v<remove_cvref_t<val_t>, any>)
                && is_copy_constructible_v<decay_t<val_t>>
        auto operator=(val_t&& val) -> any&
        {
            any(std::forward<val_t>(val)).swap(*this);
            return *this;
        }

        template <class val_t, class... args>
        auto emplace(args&&... ar) -> decay_t<val_t>&
        {
            using d_t = decay_t<val_t>;
            reset();
            if constexpr (sizeof(d_t) <= k_sbo && alignof(d_t) <= 8 && is_nothrow_move_constructible_v<d_t>)
            {
                d_t* p = std::construct_at(reinterpret_cast<d_t*>(sbo_), std::forward<args>(ar)...);
                mgr_ = &manage_sbo<d_t>;
                return *p;
            }
            else
            {
                d_t* p = new d_t(std::forward<args>(ar)...);
                heap_ = p;
                mgr_ = &manage_heap<d_t>;
                return *p;
            }
        }

        auto reset() noexcept -> void
        {
            if (mgr_ != nullptr)
            {
                mgr_(op_destroy, this, nullptr, nullptr);
                mgr_ = nullptr;
            }
        }

        auto swap(any& other) noexcept -> void
        {
            if (this != &other)
            {
                any tmp(std::move(*this));
                *this = std::move(other);
                other = std::move(tmp);
            }
        }

        [[nodiscard]] auto has_value() const noexcept -> bool
        {
            return mgr_ != nullptr;
        }

        template <class t>
        [[nodiscard]] auto try_ptr() noexcept -> t*
        {
            using d_t = remove_cv_t<t>;
            if (mgr_ == &manage_sbo<d_t> || mgr_ == &manage_heap<d_t>)
            {
                void* out = nullptr;
                mgr_(op_ptr, this, nullptr, &out);
                return static_cast<t*>(out);
            }
            return nullptr;
        }

        template <class t>
        [[nodiscard]] auto try_ptr() const noexcept -> t const*
        {
            using d_t = remove_cv_t<t>;
            if (mgr_ == &manage_sbo<d_t> || mgr_ == &manage_heap<d_t>)
            {
                void* out = nullptr;
                mgr_(op_ptr, const_cast<any*>(this), nullptr, &out);
                return static_cast<t const*>(out);
            }
            return nullptr;
        }

      private:

        static constexpr size_t k_sbo = 24;
        enum op_kind : unsigned char
        {
            op_destroy = 0,
            op_copy = 1,
            op_move = 2,
            op_ptr = 3
        };

        using mgr_fn = void (*)(op_kind, any*, any const*, void**);

        template <class t>
        static auto manage_sbo(op_kind op, any* dst, any const* src, void** out) -> void
        {
            if (op == op_destroy)
            {
                std::destroy_at(std::launder(reinterpret_cast<t*>(dst->sbo_)));
            }
            else if (op == op_copy)
            {
                std::construct_at(
                    reinterpret_cast<t*>(dst->sbo_),
                    *std::launder(reinterpret_cast<t const*>(src->sbo_))
                );
            }
            else if (op == op_move)
            {
                auto* sp = std::launder(reinterpret_cast<t*>(const_cast<any*>(src)->sbo_));
                std::construct_at(reinterpret_cast<t*>(dst->sbo_), std::move(*sp));
                std::destroy_at(sp);
            }
            else
            {
                *out = std::launder(reinterpret_cast<t*>(dst->sbo_));
            }
        }

        template <class t>
        static auto manage_heap(op_kind op, any* dst, any const* src, void** out) -> void
        {
            if (op == op_destroy)
            {
                delete static_cast<t*>(dst->heap_);
                dst->heap_ = nullptr;
            }
            else if (op == op_copy)
            {
                dst->heap_ = new t(*static_cast<t const*>(src->heap_));
            }
            else if (op == op_move)
            {
                dst->heap_ = src->heap_;
                const_cast<any*>(src)->heap_ = nullptr;
            }
            else
            {
                *out = dst->heap_;
            }
        }

        auto clear_buf() noexcept -> void
        {
            for (size_t i = 0; i < k_sbo; ++i)
            {
                sbo_[i] = 0;
            }
        }

        union
        {
            alignas(8) unsigned char sbo_[k_sbo];
            void* heap_;
        };
        mgr_fn mgr_ = nullptr;
    };

    inline auto swap(any& a, any& b) noexcept -> void
    {
        a.swap(b);
    }

    template <class t, class... args>
    [[nodiscard]] inline auto make_any(args&&... ar) -> any
    {
        return any(in_place_type<t>, std::forward<args>(ar)...);
    }

    template <class t>
    [[nodiscard]] inline auto any_cast(any* operand) noexcept -> t*
    {
        return operand != nullptr ? operand->template try_ptr<t>() : nullptr;
    }

    template <class t>
    [[nodiscard]] inline auto any_cast(any const* operand) noexcept -> t const*
    {
        return operand != nullptr ? operand->template try_ptr<t>() : nullptr;
    }

    template <class t>
    [[nodiscard]] inline auto any_cast(any& operand) -> t
    {
        using u = remove_cvref_t<t>;
        u* p = any_cast<u>(&operand);
        if (p == nullptr)
        {
            std::throw_exception(bad_any_cast());
        }
        return static_cast<t>(*p);
    }

    template <class t>
    [[nodiscard]] inline auto any_cast(any const& operand) -> t
    {
        using u = remove_cvref_t<t>;
        u const* p = any_cast<u>(&operand);
        if (p == nullptr)
        {
            std::throw_exception(bad_any_cast());
        }
        return static_cast<t>(*p);
    }

    template <class t>
    [[nodiscard]] inline auto any_cast(any&& operand) -> t
    {
        using u = remove_cvref_t<t>;
        u* p = any_cast<u>(&operand);
        if (p == nullptr)
        {
            std::throw_exception(bad_any_cast());
        }
        return static_cast<t>(std::move(*p));
    }

    template <size_t n>
    class bitset
    {
      public:

        class reference
        {
          public:

            constexpr auto operator=(bool x) noexcept -> reference&
            {
                owner_->set(pos_, x);
                return *this;
            }

            constexpr auto operator=(reference const& x) noexcept -> reference&
            {
                owner_->set(pos_, static_cast<bool>(x));
                return *this;
            }

            [[nodiscard]] constexpr operator bool() const noexcept
            {
                return owner_->test(pos_);
            }

            [[nodiscard]] constexpr auto operator~() const noexcept -> bool
            {
                return !owner_->test(pos_);
            }

            constexpr auto flip() noexcept -> reference&
            {
                owner_->flip(pos_);
                return *this;
            }

          private:

            friend class bitset;

            constexpr reference(bitset& owner, size_t pos) noexcept
                : owner_(&owner)
                , pos_(pos)
            {
            }

            bitset* owner_ = nullptr;
            size_t pos_ = 0;
        };

        constexpr bitset() noexcept
        {
            zero_words();
        }

        constexpr bitset(unsigned long long val) noexcept
        {
            zero_words();
            if constexpr (k_words > 0)
            {
                words_[0] = val;
                trim();
            }
        }

        template <class char_t>
        constexpr explicit bitset(
            char_t const* str,
            size_t len = static_cast<size_t>(-1),
            char_t zero = char_t('0'),
            char_t one = char_t('1')
        )
        {
            zero_words();
            if (str == nullptr)
            {
                return;
            }
            size_t actual_len = 0;
            while ((len == static_cast<size_t>(-1) || actual_len < len) && str[actual_len] != char_t(0))
            {
                ++actual_len;
            }
            size_t count = actual_len < n ? actual_len : n;
            for (size_t i = 0; i < count; ++i)
            {
                char_t ch = str[actual_len - 1 - i];
                if (ch == one)
                {
                    set(i, true);
                }
                else if (ch != zero)
                {
                    std::throw_exception(invalid_argument("bitset invalid character"));
                }
            }
        }

        [[nodiscard]] constexpr auto size() const noexcept -> size_t
        {
            return n;
        }

        [[nodiscard]] constexpr auto test(size_t pos) const -> bool
        {
            if (pos >= n)
            {
                std::throw_exception(out_of_range("bitset::test"));
            }
            return (words_[pos / 64] & (1ull << (pos % 64))) != 0ull;
        }

        [[nodiscard]] constexpr auto operator[](size_t pos) const noexcept -> bool
        {
            return (words_[pos / 64] & (1ull << (pos % 64))) != 0ull;
        }

        [[nodiscard]] constexpr auto operator[](size_t pos) noexcept -> reference
        {
            return reference(*this, pos);
        }

        [[nodiscard]] constexpr auto all() const noexcept -> bool
        {
            return count() == n;
        }

        [[nodiscard]] constexpr auto any() const noexcept -> bool
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                if (words_[i] != 0ull)
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] constexpr auto none() const noexcept -> bool
        {
            return !any();
        }

        [[nodiscard]] constexpr auto count() const noexcept -> size_t
        {
            size_t c = 0;
            for (size_t i = 0; i < k_words; ++i)
            {
                c += static_cast<size_t>(__builtin_popcountll(words_[i]));
            }
            return c;
        }

        constexpr auto set() noexcept -> bitset&
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] = ~0ull;
            }
            trim();
            return *this;
        }

        constexpr auto set(size_t pos, bool val = true) -> bitset&
        {
            if (pos >= n)
            {
                std::throw_exception(out_of_range("bitset::set"));
            }
            if (val)
            {
                words_[pos / 64] |= (1ull << (pos % 64));
            }
            else
            {
                words_[pos / 64] &= ~(1ull << (pos % 64));
            }
            return *this;
        }

        constexpr auto reset() noexcept -> bitset&
        {
            zero_words();
            return *this;
        }

        constexpr auto reset(size_t pos) -> bitset&
        {
            return set(pos, false);
        }

        constexpr auto flip() noexcept -> bitset&
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] = ~words_[i];
            }
            trim();
            return *this;
        }

        constexpr auto flip(size_t pos) -> bitset&
        {
            if (pos >= n)
            {
                std::throw_exception(out_of_range("bitset::flip"));
            }
            words_[pos / 64] ^= (1ull << (pos % 64));
            return *this;
        }

        constexpr auto operator&=(bitset const& rhs) noexcept -> bitset&
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] &= rhs.words_[i];
            }
            return *this;
        }

        constexpr auto operator|=(bitset const& rhs) noexcept -> bitset&
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] |= rhs.words_[i];
            }
            return *this;
        }

        constexpr auto operator^=(bitset const& rhs) noexcept -> bitset&
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] ^= rhs.words_[i];
            }
            return *this;
        }

        constexpr auto operator<<=(size_t pos) noexcept -> bitset&
        {
            if (pos >= n)
            {
                zero_words();
                return *this;
            }
            if (pos == 0)
            {
                return *this;
            }
            size_t wshift = pos / 64;
            size_t bshift = pos % 64;
            for (size_t i = k_words; i > 0; --i)
            {
                size_t dst = i - 1;
                if (dst < wshift)
                {
                    words_[dst] = 0ull;
                }
                else
                {
                    uint64_t val = words_[dst - wshift] << bshift;
                    if (bshift != 0 && dst > wshift)
                    {
                        val |= words_[dst - wshift - 1] >> (64 - bshift);
                    }
                    words_[dst] = val;
                }
            }
            trim();
            return *this;
        }

        constexpr auto operator>>=(size_t pos) noexcept -> bitset&
        {
            if (pos >= n)
            {
                zero_words();
                return *this;
            }
            if (pos == 0)
            {
                return *this;
            }
            size_t wshift = pos / 64;
            size_t bshift = pos % 64;
            for (size_t i = 0; i < k_words; ++i)
            {
                if (i + wshift >= k_words)
                {
                    words_[i] = 0ull;
                }
                else
                {
                    uint64_t val = words_[i + wshift] >> bshift;
                    if (bshift != 0 && (i + wshift + 1) < k_words)
                    {
                        val |= words_[i + wshift + 1] << (64 - bshift);
                    }
                    words_[i] = val;
                }
            }
            return *this;
        }

        [[nodiscard]] constexpr auto operator~() const noexcept -> bitset
        {
            bitset res = *this;
            res.flip();
            return res;
        }

        [[nodiscard]] constexpr auto operator<<(size_t pos) const noexcept -> bitset
        {
            bitset res = *this;
            res <<= pos;
            return res;
        }

        [[nodiscard]] constexpr auto operator>>(size_t pos) const noexcept -> bitset
        {
            bitset res = *this;
            res >>= pos;
            return res;
        }

        [[nodiscard]] constexpr auto to_ulong() const -> unsigned long
        {
            unsigned long long v = to_ullong();
            if (v > 0xFFFFFFFFull)
            {
                std::throw_exception(overflow_error("bitset::to_ulong overflow"));
            }
            return static_cast<unsigned long>(v);
        }

        [[nodiscard]] constexpr auto to_ullong() const -> unsigned long long
        {
            if constexpr (k_words == 0)
            {
                return 0ull;
            }
            for (size_t i = 1; i < k_words; ++i)
            {
                if (words_[i] != 0ull)
                {
                    std::throw_exception(overflow_error("bitset::to_ullong overflow"));
                }
            }
            return words_[0];
        }

        [[nodiscard]] constexpr auto operator==(bitset const& rhs) const noexcept -> bool
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                if (words_[i] != rhs.words_[i])
                {
                    return false;
                }
            }
            return true;
        }

      private:

        static constexpr size_t k_words = n == 0 ? 1 : ((n + 63) / 64);

        constexpr auto zero_words() noexcept -> void
        {
            for (size_t i = 0; i < k_words; ++i)
            {
                words_[i] = 0ull;
            }
        }

        constexpr auto trim() noexcept -> void
        {
            if constexpr (n == 0)
            {
                words_[0] = 0ull;
            }
            else if constexpr ((n % 64) != 0)
            {
                words_[k_words - 1] &= (1ull << (n % 64)) - 1ull;
            }
        }

        uint64_t words_[k_words];
    };

    template <size_t n>
    [[nodiscard]] constexpr auto operator&(bitset<n> const& a, bitset<n> const& b) noexcept -> bitset<n>
    {
        bitset<n> res = a;
        res &= b;
        return res;
    }

    template <size_t n>
    [[nodiscard]] constexpr auto operator|(bitset<n> const& a, bitset<n> const& b) noexcept -> bitset<n>
    {
        bitset<n> res = a;
        res |= b;
        return res;
    }

    template <size_t n>
    [[nodiscard]] constexpr auto operator^(bitset<n> const& a, bitset<n> const& b) noexcept -> bitset<n>
    {
        bitset<n> res = a;
        res ^= b;
        return res;
    }
}

export namespace luna
{
    using std::any;
    using std::any_cast;
    using std::apply;
    using std::bad_any_cast;
    using std::bad_expected_access;
    using std::bad_optional_access;
    using std::bad_variant_access;
    using std::bitset;
    using std::expected;
    using std::forward_as_tuple;
    using std::get;
    using std::get_if;
    using std::holds_alternative;
    using std::ignore;
    using std::make_any;
    using std::make_from_tuple;
    using std::make_optional;
    using std::make_tuple;
    using std::monostate;
    using std::nullopt;
    using std::nullopt_t;
    using std::optional;
    using std::tie;
    using std::tuple;
    using std::tuple_cat;
    using std::unexpect;
    using std::unexpect_t;
    using std::unexpected;
    using std::variant;
    using std::variant_alternative;
    using std::variant_alternative_t;
    using std::variant_npos;
    using std::variant_size;
    using std::variant_size_v;
    using std::visit;
}

static_assert(sizeof(std::variant<char, char>) == 2);
static_assert(sizeof(std::variant<char, short>) == 4);
