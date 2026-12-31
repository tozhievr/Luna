/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.traits;
import pal.io;

export namespace std
{
    template <class t>
    [[nodiscard]] constexpr auto move(t&& val) noexcept -> remove_reference_t<t>&&
    {
        return static_cast<remove_reference_t<t>&&>(val);
    }

    template <class t>
    [[nodiscard]] constexpr auto forward(remove_reference_t<t>& val) noexcept -> t&&
    {
        return static_cast<t&&>(val);
    }

    template <class t>
    [[nodiscard]] constexpr auto forward(remove_reference_t<t>&& val) noexcept -> t&&
    {
        static_assert(!is_lvalue_reference_v<t>, "cannot forward rvalue as lvalue");
        return static_cast<t&&>(val);
    }

    template <class t, class u>
    [[nodiscard]] constexpr auto forward_like(u&& x) noexcept -> decltype(auto)
    {
        constexpr bool is_adding_const = is_const_v<remove_reference_t<t>>;
        if constexpr (is_lvalue_reference_v<t&&>)
        {
            if constexpr (is_adding_const)
            {
                return static_cast<remove_reference_t<u> const&>(x);
            }
            else
            {
                return static_cast<remove_reference_t<u>&>(x);
            }
        }
        else
        {
            if constexpr (is_adding_const)
            {
                return static_cast<remove_reference_t<u> const&&>(x);
            }
            else
            {
                return static_cast<remove_reference_t<u>&&>(x);
            }
        }
    }

    template <class t>
    [[nodiscard]] constexpr auto move_if_noexcept(t& x) noexcept -> conditional_t<
        !is_nothrow_move_constructible_v<t> && is_copy_constructible_v<t>,
        t const&,
        t&&
    >
    {
        return std::move(x);
    }

    template <class t>
    [[nodiscard]] constexpr auto as_const(t& x) noexcept -> t const&
    {
        return x;
    }

    template <class t>
    void as_const(t const&&) = delete;

    template <class t, class u = t>
    constexpr auto exchange(t& obj, u&& new_val) noexcept(
        is_nothrow_move_constructible_v<t> && is_nothrow_assignable_v<t&, u>
    ) -> t
    {
        t old = std::move(obj);
        obj = std::forward<u>(new_val);
        return old;
    }

    template <class t>
        requires is_move_constructible_v<t> && is_move_assignable_v<t>
    constexpr auto swap(t& a, t& b) noexcept(
        is_nothrow_move_constructible_v<t> && is_nothrow_move_assignable_v<t>
    ) -> void
    {
        t tmp(std::move(a));
        a = std::move(b);
        b = std::move(tmp);
    }

    template <class t, size_t n>
    constexpr auto swap(t (&a)[n], t (&b)[n]) noexcept(noexcept(swap(*a, *b))) -> void
    {
        for (size_t i = 0; i < n; ++i)
        {
            swap(a[i], b[i]);
        }
    }

    template <class enum_t>
        requires is_enum_v<enum_t>
    [[nodiscard]] constexpr auto to_underlying(enum_t e) noexcept -> underlying_type_t<enum_t>
    {
        return static_cast<underlying_type_t<enum_t>>(e);
    }

    [[noreturn]] inline auto unreachable() noexcept -> void
    {
        luna::pal::process_abort();
        for (;;)
        {
        }
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_equal(t lhs, u rhs) noexcept -> bool
    {
        using ut = make_unsigned_t<t>;
        using uu = make_unsigned_t<u>;
        if constexpr (is_signed_v<t> == is_signed_v<u>)
        {
            return lhs == rhs;
        }
        else if constexpr (is_signed_v<t>)
        {
            return lhs >= 0 && static_cast<ut>(lhs) == rhs;
        }
        else
        {
            return rhs >= 0 && lhs == static_cast<uu>(rhs);
        }
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_not_equal(t lhs, u rhs) noexcept -> bool
    {
        return !cmp_equal(lhs, rhs);
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_less(t lhs, u rhs) noexcept -> bool
    {
        using ut = make_unsigned_t<t>;
        using uu = make_unsigned_t<u>;
        if constexpr (is_signed_v<t> == is_signed_v<u>)
        {
            return lhs < rhs;
        }
        else if constexpr (is_signed_v<t>)
        {
            return lhs < 0 || static_cast<ut>(lhs) < rhs;
        }
        else
        {
            return rhs >= 0 && lhs < static_cast<uu>(rhs);
        }
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_greater(t lhs, u rhs) noexcept -> bool
    {
        return cmp_less(rhs, lhs);
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_less_equal(t lhs, u rhs) noexcept -> bool
    {
        return !cmp_less(rhs, lhs);
    }

    template <integral t, integral u>
    [[nodiscard]] constexpr auto cmp_greater_equal(t lhs, u rhs) noexcept -> bool
    {
        return !cmp_less(lhs, rhs);
    }

    template <integral r, integral t>
    [[nodiscard]] constexpr auto in_range(t val) noexcept -> bool
    {
        constexpr r r_min = is_signed_v<r>
            ? static_cast<r>(static_cast<make_unsigned_t<r>>(1) << (sizeof(r) * 8 - 1))
            : r(0);
        constexpr r r_max = is_signed_v<r>
            ? static_cast<r>(~static_cast<make_unsigned_t<r>>(0) >> 1)
            : static_cast<r>(~static_cast<make_unsigned_t<r>>(0));
        return cmp_greater_equal(val, r_min) && cmp_less_equal(val, r_max);
    }

    struct piecewise_construct_t
    {
        explicit piecewise_construct_t() = default;
    };

    inline constexpr piecewise_construct_t piecewise_construct = piecewise_construct_t();

    struct in_place_t
    {
        explicit in_place_t() = default;
    };

    inline constexpr in_place_t in_place = in_place_t();

    template <class t>
    struct in_place_type_t
    {
        explicit in_place_type_t() = default;
    };

    template <class t>
    inline constexpr in_place_type_t<t> in_place_type = in_place_type_t<t>();

    template <size_t i>
    struct in_place_index_t
    {
        explicit in_place_index_t() = default;
    };

    template <size_t i>
    inline constexpr in_place_index_t<i> in_place_index = in_place_index_t<i>();

    struct from_range_t
    {
        explicit from_range_t() = default;
    };

    inline constexpr from_range_t from_range = from_range_t();

    template <class t, t... is>
    struct integer_sequence
    {
        using value_type = t;

        [[nodiscard]] static constexpr auto size() noexcept -> size_t
        {
            return sizeof...(is);
        }
    };

    template <size_t... is>
    using index_sequence = integer_sequence<size_t, is...>;
}

namespace luna::util_detail
{
    template <class t, class s1, class s2>
    struct concat_seq;

    template <class t, t... a, t... b>
    struct concat_seq<t, std::integer_sequence<t, a...>, std::integer_sequence<t, b...>>
    {
        using type = std::integer_sequence<t, a..., (sizeof...(a) + b)...>;
    };

    template <class t, t n>
    struct make_int_seq
    {
        using half = typename make_int_seq<t, n / 2>::type;
        using rest = typename make_int_seq<t, n - (n / 2)>::type;
        using type = typename concat_seq<t, half, rest>::type;
    };

    template <class t>
    struct make_int_seq<t, 0>
    {
        using type = std::integer_sequence<t>;
    };

    template <class t>
    struct make_int_seq<t, 1>
    {
        using type = std::integer_sequence<t, 0>;
    };
}

export namespace std
{
    template <class t, t n>
    using make_integer_sequence = typename luna::util_detail::make_int_seq<t, n>::type;

    template <size_t n>
    using make_index_sequence = make_integer_sequence<size_t, n>;

    template <class... types>
    using index_sequence_for = make_index_sequence<sizeof...(types)>;

    template <class t1, class t2>
    struct pair
    {
        using first_type = t1;
        using second_type = t2;

        t1 first;
        t2 second;

        constexpr pair()
            requires is_default_constructible_v<t1> && is_default_constructible_v<t2>
            : first()
            , second()
        {
        }

        constexpr pair(t1 const& a, t2 const& b)
            requires is_copy_constructible_v<t1> && is_copy_constructible_v<t2>
            : first(a)
            , second(b)
        {
        }

        template <class u1, class u2>
            requires is_constructible_v<t1, u1&&> && is_constructible_v<t2, u2&&>
        constexpr pair(u1&& a, u2&& b)
            : first(std::forward<u1>(a))
            , second(std::forward<u2>(b))
        {
        }

        template <class u1, class u2>
            requires is_constructible_v<t1, u1 const&> && is_constructible_v<t2, u2 const&>
        constexpr pair(pair<u1, u2> const& p)
            : first(p.first)
            , second(p.second)
        {
        }

        template <class u1, class u2>
            requires is_constructible_v<t1, u1&&> && is_constructible_v<t2, u2&&>
        constexpr pair(pair<u1, u2>&& p)
            : first(std::forward<u1>(p.first))
            , second(std::forward<u2>(p.second))
        {
        }

        pair(pair const&) = default;
        pair(pair&&) = default;

        constexpr auto operator=(pair const& p) -> pair&
            requires is_copy_assignable_v<t1> && is_copy_assignable_v<t2>
        {
            first = p.first;
            second = p.second;
            return *this;
        }

        constexpr auto operator=(pair&& p) noexcept(
            is_nothrow_move_assignable_v<t1> && is_nothrow_move_assignable_v<t2>
        ) -> pair&
            requires is_move_assignable_v<t1> && is_move_assignable_v<t2>
        {
            first = std::move(p.first);
            second = std::move(p.second);
            return *this;
        }

        template <class u1, class u2>
            requires is_assignable_v<t1&, u1 const&> && is_assignable_v<t2&, u2 const&>
        constexpr auto operator=(pair<u1, u2> const& p) -> pair&
        {
            first = p.first;
            second = p.second;
            return *this;
        }

        template <class u1, class u2>
            requires is_assignable_v<t1&, u1&&> && is_assignable_v<t2&, u2&&>
        constexpr auto operator=(pair<u1, u2>&& p) -> pair&
        {
            first = std::forward<u1>(p.first);
            second = std::forward<u2>(p.second);
            return *this;
        }

        constexpr auto swap(pair& other) noexcept(
            is_nothrow_swappable_v<t1> && is_nothrow_swappable_v<t2>
        ) -> void
        {
            using std::swap;
            swap(first, other.first);
            swap(second, other.second);
        }

        [[nodiscard]] constexpr auto operator==(pair const&) const -> bool = default;
        [[nodiscard]] constexpr auto operator<=>(pair const&) const = default;
    };

    template <class t1, class t2>
    pair(t1, t2) -> pair<t1, t2>;

    template <class t1, class t2>
    [[nodiscard]] constexpr auto make_pair(t1&& a, t2&& b)
        -> pair<unwrap_ref_decay_t<t1>, unwrap_ref_decay_t<t2>>
    {
        return pair<unwrap_ref_decay_t<t1>, unwrap_ref_decay_t<t2>>(
            std::forward<t1>(a),
            std::forward<t2>(b)
        );
    }

    template <class t1, class t2>
    constexpr auto swap(pair<t1, t2>& a, pair<t1, t2>& b) noexcept(noexcept(a.swap(b))) -> void
    {
        a.swap(b);
    }

    template <class t>
    struct tuple_size;

    template <class t>
        requires requires
        {
            tuple_size<t>::value;
        }
    struct tuple_size<t const> : integral_constant<size_t, tuple_size<t>::value>
    {
    };

    template <class t>
        requires requires
        {
            tuple_size<t>::value;
        }
    struct tuple_size<t volatile> : integral_constant<size_t, tuple_size<t>::value>
    {
    };

    template <class t>
        requires requires
        {
            tuple_size<t>::value;
        }
    struct tuple_size<t const volatile> : integral_constant<size_t, tuple_size<t>::value>
    {
    };

    template <class t>
    inline constexpr size_t tuple_size_v = tuple_size<t>::value;

    template <size_t i, class t>
    struct tuple_element;

    template <size_t i, class t>
    struct tuple_element<i, t const>
    {
        using type = add_const_t<typename tuple_element<i, t>::type>;
    };

    template <size_t i, class t>
    struct tuple_element<i, t volatile>
    {
        using type = add_volatile_t<typename tuple_element<i, t>::type>;
    };

    template <size_t i, class t>
    struct tuple_element<i, t const volatile>
    {
        using type = add_cv_t<typename tuple_element<i, t>::type>;
    };

    template <size_t i, class t>
    using tuple_element_t = typename tuple_element<i, t>::type;

    template <class t1, class t2>
    struct tuple_size<pair<t1, t2>> : integral_constant<size_t, 2>
    {
    };

    template <class t1, class t2>
    struct tuple_element<0, pair<t1, t2>>
    {
        using type = t1;
    };

    template <class t1, class t2>
    struct tuple_element<1, pair<t1, t2>>
    {
        using type = t2;
    };

    template <size_t i, class t1, class t2>
        requires (i < 2)
    [[nodiscard]] constexpr auto get(pair<t1, t2>& p) noexcept -> tuple_element_t<i, pair<t1, t2>>&
    {
        if constexpr (i == 0)
        {
            return p.first;
        }
        else
        {
            return p.second;
        }
    }

    template <size_t i, class t1, class t2>
        requires (i < 2)
    [[nodiscard]] constexpr auto get(pair<t1, t2> const& p) noexcept -> tuple_element_t<i, pair<t1, t2>> const&
    {
        if constexpr (i == 0)
        {
            return p.first;
        }
        else
        {
            return p.second;
        }
    }

    template <size_t i, class t1, class t2>
        requires (i < 2)
    [[nodiscard]] constexpr auto get(pair<t1, t2>&& p) noexcept -> tuple_element_t<i, pair<t1, t2>>&&
    {
        if constexpr (i == 0)
        {
            return std::forward<t1>(p.first);
        }
        else
        {
            return std::forward<t2>(p.second);
        }
    }

    template <size_t i, class t1, class t2>
        requires (i < 2)
    [[nodiscard]] constexpr auto get(pair<t1, t2> const&& p) noexcept -> tuple_element_t<i, pair<t1, t2>> const&&
    {
        if constexpr (i == 0)
        {
            return std::forward<t1 const>(p.first);
        }
        else
        {
            return std::forward<t2 const>(p.second);
        }
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<t, u>& p) noexcept -> t&
    {
        return p.first;
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<t, u> const& p) noexcept -> t const&
    {
        return p.first;
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<t, u>&& p) noexcept -> t&&
    {
        return std::forward<t>(p.first);
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<u, t>& p) noexcept -> t&
    {
        return p.second;
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<u, t> const& p) noexcept -> t const&
    {
        return p.second;
    }

    template <class t, class u>
        requires (!is_same_v<t, u>)
    [[nodiscard]] constexpr auto get(pair<u, t>&& p) noexcept -> t&&
    {
        return std::forward<t>(p.second);
    }

    template <class e>
    class initializer_list
    {
      public:

        using value_type = e;
        using reference = e const&;
        using const_reference = e const&;
        using size_type = size_t;
        using iterator = e const*;
        using const_iterator = e const*;

        constexpr initializer_list() noexcept = default;

        [[nodiscard]] constexpr auto size() const noexcept -> size_type
        {
            return static_cast<size_type>(end_ - begin_);
        }

        [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator
        {
            return begin_;
        }

        [[nodiscard]] constexpr auto end() const noexcept -> const_iterator
        {
            return end_;
        }

      private:

        e const* begin_ = nullptr;
        e const* end_ = nullptr;

        constexpr initializer_list(e const* b, e const* e_ptr) noexcept
            : begin_(b)
            , end_(e_ptr)
        {
        }
    };

    template <class e>
    [[nodiscard]] constexpr auto begin(initializer_list<e> il) noexcept -> e const*
    {
        return il.begin();
    }

    template <class e>
    [[nodiscard]] constexpr auto end(initializer_list<e> il) noexcept -> e const*
    {
        return il.end();
    }

    struct source_location
    {
        char const* file_ = "";
        char const* func_ = "";
        uint_least32_t line_ = 0;
        uint_least32_t col_ = 0;

        constexpr source_location() noexcept = default;

        [[nodiscard]] static consteval auto current(
            char const* f = __builtin_FILE(),
            char const* fn = __builtin_FUNCTION(),
            uint_least32_t l = __builtin_LINE(),
            uint_least32_t c = __builtin_COLUMN()
        ) noexcept -> source_location
        {
            source_location loc;
            loc.file_ = f;
            loc.func_ = fn;
            loc.line_ = l;
            loc.col_ = c;
            return loc;
        }

        [[nodiscard]] constexpr auto line() const noexcept -> uint_least32_t
        {
            return line_;
        }

        [[nodiscard]] constexpr auto column() const noexcept -> uint_least32_t
        {
            return col_;
        }

        [[nodiscard]] constexpr auto file_name() const noexcept -> char const*
        {
            return file_;
        }

        [[nodiscard]] constexpr auto function_name() const noexcept -> char const*
        {
            return func_;
        }
    };

    [[nodiscard]] inline auto is_debugger_present() noexcept -> bool
    {
        return luna::pal::is_debugger_present();
    }

    inline auto breakpoint() noexcept -> void
    {
        luna::pal::debug_break();
    }

    inline auto breakpoint_if_debugging() noexcept -> void
    {
        if (is_debugger_present())
        {
            breakpoint();
        }
    }
}

export namespace std::contracts
{
    enum class assertion_kind : unsigned char
    {
        pre = 1,
        post = 2,
        assert = 3
    };

    enum class evaluation_semantic : unsigned char
    {
        ignore = 1,
        observe = 2,
        enforce = 3,
        quick_enforce = 4
    };

    enum class detection_mode : unsigned char
    {
        unspecified = 0,
        predicate_false = 1,
        evaluation_exception = 2
    };

    class contract_violation
    {
      public:

        constexpr contract_violation() noexcept = default;

        constexpr contract_violation(
            source_location loc,
            char const* msg,
            assertion_kind k,
            evaluation_semantic sem,
            detection_mode mode = detection_mode::predicate_false
        ) noexcept
            : loc_(loc)
            , comment_(msg != nullptr ? msg : "")
            , kind_(k)
            , semantic_(sem)
            , mode_(mode)
        {
        }

        contract_violation(contract_violation const&) = delete;
        auto operator=(contract_violation const&) -> contract_violation& = delete;

        [[nodiscard]] constexpr auto comment() const noexcept -> char const*
        {
            return comment_;
        }

        [[nodiscard]] constexpr auto detection_mode() const noexcept -> std::contracts::detection_mode
        {
            return mode_;
        }

        [[nodiscard]] constexpr auto evaluation_semantic() const noexcept -> std::contracts::evaluation_semantic
        {
            return semantic_;
        }

        [[nodiscard]] constexpr auto is_terminating() const noexcept -> bool
        {
            return semantic_ == std::contracts::evaluation_semantic::enforce
                || semantic_ == std::contracts::evaluation_semantic::quick_enforce;
        }

        [[nodiscard]] constexpr auto kind() const noexcept -> assertion_kind
        {
            return kind_;
        }

        [[nodiscard]] constexpr auto location() const noexcept -> source_location
        {
            return loc_;
        }

      private:

        source_location loc_;
        char const* comment_ = "";
        assertion_kind kind_ = assertion_kind::assert;
        std::contracts::evaluation_semantic semantic_ = std::contracts::evaluation_semantic::enforce;
        std::contracts::detection_mode mode_ = std::contracts::detection_mode::predicate_false;
    };

    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline auto invoke_default_contract_violation_handler(contract_violation const&) noexcept -> void
    {
        luna::pal::process_abort();
    }
}

export namespace luna
{
    using std::as_const;
    using std::breakpoint;
    using std::breakpoint_if_debugging;
    using std::cmp_equal;
    using std::cmp_greater;
    using std::cmp_greater_equal;
    using std::cmp_less;
    using std::cmp_less_equal;
    using std::cmp_not_equal;
    using std::exchange;
    using std::forward;
    using std::forward_like;
    using std::from_range;
    using std::from_range_t;
    using std::get;
    using std::in_place;
    using std::in_place_index;
    using std::in_place_index_t;
    using std::in_place_t;
    using std::in_place_type;
    using std::in_place_type_t;
    using std::in_range;
    using std::index_sequence;
    using std::index_sequence_for;
    using std::initializer_list;
    using std::integer_sequence;
    using std::is_debugger_present;
    using std::make_index_sequence;
    using std::make_integer_sequence;
    using std::make_pair;
    using std::move;
    using std::move_if_noexcept;
    using std::pair;
    using std::piecewise_construct;
    using std::piecewise_construct_t;
    using std::source_location;
    using std::swap;
    using std::to_underlying;
    using std::tuple_element;
    using std::tuple_element_t;
    using std::tuple_size;
    using std::tuple_size_v;
    using std::unreachable;
}

static_assert(sizeof(std::initializer_list<int>) == 16 && alignof(std::initializer_list<int>) == 8);
static_assert(sizeof(std::source_location) == 24 && alignof(std::source_location) == 8);
