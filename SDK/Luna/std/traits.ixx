/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.identity;
export import std.types;

export namespace std
{
    template <class t, t v>
    struct integral_constant
    {
        static constexpr t value = v;
        using value_type = t;
        using type = integral_constant;

        constexpr operator value_type() const noexcept
        {
            return value;
        }

        [[nodiscard]] constexpr auto operator()() const noexcept -> value_type
        {
            return value;
        }
    };

    template <bool v>
    using bool_constant = integral_constant<bool, v>;
    using true_type = bool_constant<true>;
    using false_type = bool_constant<false>;

    template <class t>
    struct type_identity
    {
        using type = t;
    };

    template <class t>
    using type_identity_t = typename type_identity<t>::type;

    template <class...>
    using void_t = void;

    template <bool b, class t = void>
    struct enable_if
    {
    };

    template <class t>
    struct enable_if<true, t>
    {
        using type = t;
    };

    template <bool b, class t = void>
    using enable_if_t = typename enable_if<b, t>::type;

    template <bool B, typename T, typename F>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct conditional
    {
        using type = F;
    };

    template <typename T, typename F>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct conditional<true, T, F>
    {
        using type = T;
    };

    template <bool B, typename T, typename F>
    using conditional_t = typename conditional<B, T, F>::type;

    template <class...>
    struct conjunction : true_type
    {
    };

    template <class b1>
    struct conjunction<b1> : b1
    {
    };

    template <class b1, class... bn>
    struct conjunction<b1, bn...> : conditional_t<static_cast<bool>(b1::value), conjunction<bn...>, b1>
    {
    };

    template <class... b>
    inline constexpr bool conjunction_v = conjunction<b...>::value;

    template <class...>
    struct disjunction : false_type
    {
    };

    template <class b1>
    struct disjunction<b1> : b1
    {
    };

    template <class b1, class... bn>
    struct disjunction<b1, bn...> : conditional_t<static_cast<bool>(b1::value), b1, disjunction<bn...>>
    {
    };

    template <class... b>
    inline constexpr bool disjunction_v = disjunction<b...>::value;

    template <class b>
    struct negation : bool_constant<!static_cast<bool>(b::value)>
    {
    };

    template <class b>
    inline constexpr bool negation_v = negation<b>::value;

    template <class t>
    struct remove_const
    {
        using type = t;
    };

    template <class t>
    struct remove_const<t const>
    {
        using type = t;
    };

    template <class t>
    using remove_const_t = typename remove_const<t>::type;

    template <class t>
    struct remove_volatile
    {
        using type = t;
    };

    template <class t>
    struct remove_volatile<t volatile>
    {
        using type = t;
    };

    template <class t>
    using remove_volatile_t = typename remove_volatile<t>::type;

    template <class t>
    struct remove_cv
    {
        using type = remove_volatile_t<remove_const_t<t>>;
    };

    template <class t>
    using remove_cv_t = typename remove_cv<t>::type;

    template <class t>
    struct add_const
    {
        using type = t const;
    };

    template <class t>
    using add_const_t = typename add_const<t>::type;

    template <class t>
    struct add_volatile
    {
        using type = t volatile;
    };

    template <class t>
    using add_volatile_t = typename add_volatile<t>::type;

    template <class t>
    struct add_cv
    {
        using type = t const volatile;
    };

    template <class t>
    using add_cv_t = typename add_cv<t>::type;

    template <class t>
    struct remove_reference
    {
        using type = t;
    };

    template <class t>
    struct remove_reference<t&>
    {
        using type = t;
    };

    template <class t>
    struct remove_reference<t&&>
    {
        using type = t;
    };

    template <class t>
    using remove_reference_t = typename remove_reference<t>::type;

    template <class t>
    struct remove_cvref
    {
        using type = remove_cv_t<remove_reference_t<t>>;
    };

    template <class t>
    using remove_cvref_t = typename remove_cvref<t>::type;

    template <class t, class = void>
    struct add_lvalue_reference
    {
        using type = t;
    };

    template <class t>
    struct add_lvalue_reference<t, void_t<t&>>
    {
        using type = t&;
    };

    template <class t>
    using add_lvalue_reference_t = typename add_lvalue_reference<t>::type;

    template <class t, class = void>
    struct add_rvalue_reference
    {
        using type = t;
    };

    template <class t>
    struct add_rvalue_reference<t, void_t<t&&>>
    {
        using type = t&&;
    };

    template <class t>
    using add_rvalue_reference_t = typename add_rvalue_reference<t>::type;

    template <class t>
    auto declval() noexcept -> add_rvalue_reference_t<t>;

    template <class t>
    struct remove_pointer
    {
        using type = t;
    };

    template <class t>
    struct remove_pointer<t*>
    {
        using type = t;
    };

    template <class t>
    struct remove_pointer<t* const>
    {
        using type = t;
    };

    template <class t>
    struct remove_pointer<t* volatile>
    {
        using type = t;
    };

    template <class t>
    struct remove_pointer<t* const volatile>
    {
        using type = t;
    };

    template <class t>
    using remove_pointer_t = typename remove_pointer<t>::type;

    template <class t, class = void>
    struct add_pointer
    {
        using type = t;
    };

    template <class t>
    struct add_pointer<t, void_t<remove_reference_t<t>*>>
    {
        using type = remove_reference_t<t>*;
    };

    template <class t>
    using add_pointer_t = typename add_pointer<t>::type;

    template <class t>
    struct remove_extent
    {
        using type = t;
    };

    template <class t>
    struct remove_extent<t[]>
    {
        using type = t;
    };

    template <class t, size_t n>
    struct remove_extent<t[n]>
    {
        using type = t;
    };

    template <class t>
    using remove_extent_t = typename remove_extent<t>::type;

    template <class t>
    struct remove_all_extents
    {
        using type = t;
    };

    template <class t>
    struct remove_all_extents<t[]>
    {
        using type = typename remove_all_extents<t>::type;
    };

    template <class t, size_t n>
    struct remove_all_extents<t[n]>
    {
        using type = typename remove_all_extents<t>::type;
    };

    template <class t>
    using remove_all_extents_t = typename remove_all_extents<t>::type;

    template <class t>
    struct is_const : false_type
    {
    };

    template <class t>
    struct is_const<t const> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_const_v = is_const<t>::value;

    template <class t>
    struct is_volatile : false_type
    {
    };

    template <class t>
    struct is_volatile<t volatile> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_volatile_v = is_volatile<t>::value;

    template <class t>
    struct is_lvalue_reference : false_type
    {
    };

    template <class t>
    struct is_lvalue_reference<t&> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_lvalue_reference_v = is_lvalue_reference<t>::value;

    template <class t>
    struct is_rvalue_reference : false_type
    {
    };

    template <class t>
    struct is_rvalue_reference<t&&> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_rvalue_reference_v = is_rvalue_reference<t>::value;

    template <class t>
    inline constexpr bool is_reference_v = is_lvalue_reference_v<t> || is_rvalue_reference_v<t>;

    template <class t>
    struct is_reference : bool_constant<is_reference_v<t>>
    {
    };

    template <class t>
    struct is_void : is_same<remove_cv_t<t>, void>
    {
    };

    template <class t>
    inline constexpr bool is_void_v = is_void<t>::value;

    template <class t>
    struct is_null_pointer : is_same<remove_cv_t<t>, nullptr_t>
    {
    };

    template <class t>
    inline constexpr bool is_null_pointer_v = is_null_pointer<t>::value;

    template <class t>
    struct is_pointer : false_type
    {
    };

    template <class t>
    struct is_pointer<t*> : true_type
    {
    };

    template <class t>
    struct is_pointer<t* const> : true_type
    {
    };

    template <class t>
    struct is_pointer<t* volatile> : true_type
    {
    };

    template <class t>
    struct is_pointer<t* const volatile> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_pointer_v = is_pointer<t>::value;

    template <class t>
    struct is_array : false_type
    {
    };

    template <class t>
    struct is_array<t[]> : true_type
    {
    };

    template <class t, size_t n>
    struct is_array<t[n]> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_array_v = is_array<t>::value;

    template <class t>
    struct is_bounded_array : false_type
    {
    };

    template <class t, size_t n>
    struct is_bounded_array<t[n]> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_bounded_array_v = is_bounded_array<t>::value;

    template <class t>
    struct is_unbounded_array : false_type
    {
    };

    template <class t>
    struct is_unbounded_array<t[]> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_unbounded_array_v = is_unbounded_array<t>::value;

    template <class t>
    struct is_function : bool_constant<!is_const_v<t const> && !is_reference_v<t>>
    {
    };

    template <class r, class... a>
    struct is_function<r(a...)> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) volatile> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const volatile> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) noexcept> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const noexcept> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) volatile noexcept> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const volatile noexcept> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) &> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const &> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) &&> : true_type
    {
    };

    template <class r, class... a>
    struct is_function<r(a...) const &&> : true_type
    {
    };

    template <class t>
    inline constexpr bool is_function_v = is_function<t>::value;
}

namespace luna::traits_detail
{
    template <class t>
    struct integral_base : std::false_type
    {
    };

    template <>
    struct integral_base<bool> : std::true_type
    {
    };
    template <>
    struct integral_base<char> : std::true_type
    {
    };
    template <>
    struct integral_base<signed char> : std::true_type
    {
    };
    template <>
    struct integral_base<unsigned char> : std::true_type
    {
    };
    template <>
    struct integral_base<char8_t> : std::true_type
    {
    };
    template <>
    struct integral_base<char16_t> : std::true_type
    {
    };
    template <>
    struct integral_base<char32_t> : std::true_type
    {
    };
    template <>
    struct integral_base<wchar_t> : std::true_type
    {
    };
    template <>
    struct integral_base<short> : std::true_type
    {
    };
    template <>
    struct integral_base<unsigned short> : std::true_type
    {
    };
    template <>
    struct integral_base<int> : std::true_type
    {
    };
    template <>
    struct integral_base<unsigned int> : std::true_type
    {
    };
    template <>
    struct integral_base<long> : std::true_type
    {
    };
    template <>
    struct integral_base<unsigned long> : std::true_type
    {
    };
    template <>
    struct integral_base<long long> : std::true_type
    {
    };
    template <>
    struct integral_base<unsigned long long> : std::true_type
    {
    };

    template <class t>
    struct float_base : std::false_type
    {
    };

    template <>
    struct float_base<float> : std::true_type
    {
    };
    template <>
    struct float_base<double> : std::true_type
    {
    };
    template <>
    struct float_base<long double> : std::true_type
    {
    };

    template <class t>
    struct mptr_helper : std::false_type
    {
    };

    template <class t, class c>
    struct mptr_helper<t c::*> : std::true_type
    {
    };

    template <class t>
    struct mfn_helper : std::false_type
    {
    };

    template <class t, class c>
    struct mfn_helper<t c::*> : std::is_function<t>
    {
    };
}

export namespace std
{
    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_integral
        : luna::traits_detail::integral_base<remove_cv_t<T>>
    {
    };

    template <typename T>
    inline constexpr bool is_integral_v = is_integral<T>::value;

    template <typename T>
    [[luna_comptime, luna_novtable, luna_always_inline]] struct is_floating_point
        : luna::traits_detail::float_base<remove_cv_t<T>>
    {
    };

    template <typename T>
    inline constexpr bool is_floating_point_v = is_floating_point<T>::value;

    template <class t>
    inline constexpr bool is_arithmetic_v = is_integral_v<t> || is_floating_point_v<t>;

    template <class t>
    struct is_arithmetic : bool_constant<is_arithmetic_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_fundamental_v = is_arithmetic_v<t> || is_void_v<t> || is_null_pointer_v<t>;

    template <class t>
    struct is_fundamental : bool_constant<is_fundamental_v<t>>
    {
    };

    template <class t>
    struct is_member_pointer : luna::traits_detail::mptr_helper<remove_cv_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_member_pointer_v = is_member_pointer<t>::value;

    template <class t>
    struct is_member_function_pointer : luna::traits_detail::mfn_helper<remove_cv_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_member_function_pointer_v = is_member_function_pointer<t>::value;

    template <class t>
    struct is_member_object_pointer : bool_constant<is_member_pointer_v<t> && !is_member_function_pointer_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_member_object_pointer_v = is_member_object_pointer<t>::value;

    template <class t>
    inline constexpr bool is_enum_v = __is_enum(t);

    template <class t>
    struct is_enum : bool_constant<is_enum_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_class_v = __is_class(t);

    template <class t>
    struct is_class : bool_constant<is_class_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_union_v =
        !is_void_v<t>
        && !is_null_pointer_v<t>
        && !is_arithmetic_v<t>
        && !is_array_v<t>
        && !is_function_v<t>
        && !is_reference_v<t>
        && !is_pointer_v<t>
        && !is_member_pointer_v<t>
        && !is_enum_v<t>
        && !is_class_v<t>;

    template <class t>
    struct is_union : bool_constant<is_union_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_scalar_v =
        is_arithmetic_v<t>
        || is_enum_v<t>
        || is_pointer_v<t>
        || is_member_pointer_v<t>
        || is_null_pointer_v<t>;

    template <class t>
    struct is_scalar : bool_constant<is_scalar_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_object_v =
        is_scalar_v<t>
        || is_array_v<t>
        || is_union_v<t>
        || is_class_v<t>;

    template <class t>
    struct is_object : bool_constant<is_object_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_compound_v = !is_fundamental_v<t>;

    template <class t>
    struct is_compound : bool_constant<is_compound_v<t>>
    {
    };

    template <class t, bool = is_arithmetic_v<t>>
    struct is_signed_impl : false_type
    {
    };

    template <class t>
    struct is_signed_impl<t, true> : bool_constant<(remove_cv_t<t>(-1) < remove_cv_t<t>(0))>
    {
    };

    template <class t>
    struct is_signed : is_signed_impl<t>
    {
    };

    template <class t>
    inline constexpr bool is_signed_v = is_signed<t>::value;

    template <class t, bool = is_arithmetic_v<t>>
    struct is_unsigned_impl : false_type
    {
    };

    template <class t>
    struct is_unsigned_impl<t, true> : bool_constant<(remove_cv_t<t>(0) < remove_cv_t<t>(-1))>
    {
    };

    template <class t>
    struct is_unsigned : is_unsigned_impl<t>
    {
    };

    template <class t>
    inline constexpr bool is_unsigned_v = is_unsigned<t>::value;

    template <class t, bool = is_enum_v<t>>
    struct is_scoped_enum : false_type
    {
    };

    template <class t>
    inline constexpr bool is_scoped_enum_helper_v = !__is_convertible_to(t, int);

    template <class t>
    struct is_scoped_enum<t, true> : bool_constant<is_scoped_enum_helper_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_scoped_enum_v = is_scoped_enum<t>::value;

    template <class t>
    inline constexpr bool is_empty_v = __is_empty(t);

    template <class t>
    struct is_empty : bool_constant<is_empty_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_trivially_copyable_v = __is_trivially_copyable(t);

    template <class t>
    struct is_trivially_copyable : bool_constant<is_trivially_copyable_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_trivially_destructible_v = __is_trivially_destructible(t);

    template <class t>
    struct is_trivially_destructible : bool_constant<is_trivially_destructible_v<t>>
    {
    };

    template <class t, bool = is_class_v<t>>
    struct is_polymorphic_helper : false_type
    {
    };

    template <class t>
    struct is_polymorphic_helper<t, true> : bool_constant<requires(t* p)
    {
        dynamic_cast<void const volatile*>(p);
    }>
    {
    };

    template <class t>
    inline constexpr bool is_polymorphic_v = is_polymorphic_helper<t>::value;

    template <class t>
    struct is_polymorphic : bool_constant<is_polymorphic_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_abstract_v = __is_abstract(t);

    template <class t>
    struct is_abstract : bool_constant<is_abstract_v<t>>
    {
    };

    template <class t>
    struct is_final : bool_constant<__is_final(t)>
    {
    };

    template <class t>
    inline constexpr bool is_final_v = is_final<t>::value;

    template <class t>
    inline constexpr bool is_standard_layout_v = __is_standard_layout(t);

    template <class t>
    struct is_standard_layout : bool_constant<is_standard_layout_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_aggregate_v = __is_aggregate(t);

    template <class t>
    struct is_aggregate : bool_constant<is_aggregate_v<t>>
    {
    };

    template <class b, class d>
    inline constexpr bool is_base_of_v = __is_base_of(b, d);

    template <class b, class d>
    struct is_base_of : bool_constant<is_base_of_v<b, d>>
    {
    };

    template <class b, class d>
    inline constexpr bool is_virtual_base_of_v = __builtin_is_virtual_base_of(b, d);

    template <class b, class d>
    struct is_virtual_base_of : bool_constant<is_virtual_base_of_v<b, d>>
    {
    };

    template <class from, class to>
    inline constexpr bool is_convertible_v = __is_convertible_to(from, to);

    template <class from, class to>
    struct is_convertible : bool_constant<is_convertible_v<from, to>>
    {
    };

    template <class from, class to>
    inline constexpr bool is_nothrow_convertible_v =
        (is_void_v<from> && is_void_v<to>)
        || (is_convertible_v<from, to> && requires(void (*fn)(to) noexcept)
        {
            {
                fn(declval<from>())
            } noexcept;
        });

    template <class from, class to>
    struct is_nothrow_convertible : bool_constant<is_nothrow_convertible_v<from, to>>
    {
    };

    template <class t, class... args>
    inline constexpr bool is_constructible_v = __is_constructible(t, args...);

    template <class t, class... args>
    struct is_constructible : bool_constant<is_constructible_v<t, args...>>
    {
    };

    template <class t, class... args>
    inline constexpr bool is_nothrow_constructible_v = __is_nothrow_constructible(t, args...);

    template <class t, class... args>
    struct is_nothrow_constructible : bool_constant<is_nothrow_constructible_v<t, args...>>
    {
    };

    template <class t, class... args>
    struct is_trivially_constructible
        : bool_constant<is_constructible_v<t, args...> && is_trivially_copyable_v<remove_all_extents_t<t>>>
    {
    };

    template <class t, class... args>
    inline constexpr bool is_trivially_constructible_v = is_trivially_constructible<t, args...>::value;

    template <class t>
    struct is_default_constructible : is_constructible<t>
    {
    };

    template <class t>
    inline constexpr bool is_default_constructible_v = is_default_constructible<t>::value;

    template <class t>
    struct is_nothrow_default_constructible : is_nothrow_constructible<t>
    {
    };

    template <class t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool is_nothrow_default_constructible_v = is_nothrow_default_constructible<t>::value;

    template <class t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    struct is_trivially_default_constructible : is_trivially_constructible<t>
    {
    };

    template <class t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool is_trivially_default_constructible_v = is_trivially_default_constructible<t>::value;

    template <class t>
    struct is_copy_constructible : is_constructible<t, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    inline constexpr bool is_copy_constructible_v = is_copy_constructible<t>::value;

    template <class t>
    struct is_nothrow_copy_constructible : is_nothrow_constructible<t, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_copy_constructible_v = is_nothrow_copy_constructible<t>::value;

    template <class t>
    struct is_trivially_copy_constructible : is_trivially_constructible<t, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool is_trivially_copy_constructible_v = is_trivially_copy_constructible<t>::value;

    template <class t>
    struct is_move_constructible : is_constructible<t, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_move_constructible_v = is_move_constructible<t>::value;

    template <class t>
    struct is_nothrow_move_constructible : is_nothrow_constructible<t, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_move_constructible_v = is_nothrow_move_constructible<t>::value;

    template <class t>
    struct is_trivially_move_constructible : is_trivially_constructible<t, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool is_trivially_move_constructible_v = is_trivially_move_constructible<t>::value;

    template <class t, class u>
    inline constexpr bool is_assignable_v = requires
    {
        declval<t>() = declval<u>();
    };

    template <class t, class u>
    struct is_assignable : bool_constant<is_assignable_v<t, u>>
    {
    };

    template <class t, class u>
    inline constexpr bool is_nothrow_assignable_v = requires
    {
        {
            declval<t>() = declval<u>()
        } noexcept;
    };

    template <class t, class u>
    struct is_nothrow_assignable : bool_constant<is_nothrow_assignable_v<t, u>>
    {
    };

    template <class t, class u>
    struct is_trivially_assignable
        : bool_constant<is_assignable_v<t, u> && is_trivially_copyable_v<remove_reference_t<t>>>
    {
    };

    template <class t, class u>
    inline constexpr bool is_trivially_assignable_v = is_trivially_assignable<t, u>::value;

    template <class t>
    struct is_copy_assignable : is_assignable<add_lvalue_reference_t<t>, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    inline constexpr bool is_copy_assignable_v = is_copy_assignable<t>::value;

    template <class t>
    struct is_nothrow_copy_assignable
        : is_nothrow_assignable<add_lvalue_reference_t<t>, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_copy_assignable_v = is_nothrow_copy_assignable<t>::value;

    template <class t>
    struct is_trivially_copy_assignable
        : is_trivially_assignable<add_lvalue_reference_t<t>, add_lvalue_reference_t<t const>>
    {
    };

    template <class t>
    inline constexpr bool is_trivially_copy_assignable_v = is_trivially_copy_assignable<t>::value;

    template <class t>
    struct is_move_assignable : is_assignable<add_lvalue_reference_t<t>, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_move_assignable_v = is_move_assignable<t>::value;

    template <class t>
    struct is_nothrow_move_assignable : is_nothrow_assignable<add_lvalue_reference_t<t>, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_move_assignable_v = is_nothrow_move_assignable<t>::value;

    template <class t>
    struct is_trivially_move_assignable
        : is_trivially_assignable<add_lvalue_reference_t<t>, add_rvalue_reference_t<t>>
    {
    };

    template <class t>
    inline constexpr bool is_trivially_move_assignable_v = is_trivially_move_assignable<t>::value;

    template <class t>
    inline constexpr bool is_destructible_v = __is_destructible(t);

    template <class t>
    struct is_destructible : bool_constant<is_destructible_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_destructible_v = __is_nothrow_destructible(t);

    template <class t>
    struct is_nothrow_destructible : bool_constant<is_nothrow_destructible_v<t>>
    {
    };

    template <class t>
    struct is_trivial : bool_constant<is_trivially_copyable_v<t> && is_trivially_default_constructible_v<t>>
    {
    };

    template <class t>
    inline constexpr bool is_trivial_v = is_trivial<t>::value;

    template <class t>
    struct is_implicit_lifetime : bool_constant<
        is_scalar_v<t>
        || is_array_v<t>
        || (is_aggregate_v<t> && is_trivially_destructible_v<t>)
        || is_trivially_copyable_v<t>
    >
    {
    };

    template <class t>
    inline constexpr bool is_implicit_lifetime_v = is_implicit_lifetime<t>::value;

    template <class t>
    struct has_virtual_destructor : bool_constant<is_polymorphic_v<t>>
    {
    };

    template <class t>
    inline constexpr bool has_virtual_destructor_v = has_virtual_destructor<t>::value;

    template <class t, class u>
    struct is_layout_compatible : bool_constant<is_same_v<remove_cv_t<t>, remove_cv_t<u>>>
    {
    };

    template <class t, class u>
    inline constexpr bool is_layout_compatible_v = is_layout_compatible<t, u>::value;

    template <class b, class d>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    struct is_pointer_interconvertible_base_of : bool_constant<is_base_of_v<b, d> && is_standard_layout_v<d>>
    {
    };

    template <class b, class d>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool is_pointer_interconvertible_base_of_v =
        is_pointer_interconvertible_base_of<b, d>::value;

    template <class t, class u>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    struct reference_constructs_from_temporary : false_type
    {
    };

    template <class t, class u>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool reference_constructs_from_temporary_v =
        reference_constructs_from_temporary<t, u>::value;

    template <class t, class u>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    struct reference_converts_from_temporary : false_type
    {
    };

    template <class t, class u>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    inline constexpr bool reference_converts_from_temporary_v =
        reference_converts_from_temporary<t, u>::value;

    template <class t>
    struct alignment_of : integral_constant<size_t, alignof(t)>
    {
    };

    template <class t>
    inline constexpr size_t alignment_of_v = alignment_of<t>::value;

    template <class t>
    struct rank : integral_constant<size_t, 0>
    {
    };

    template <class t>
    struct rank<t[]> : integral_constant<size_t, rank<t>::value + 1>
    {
    };

    template <class t, size_t n>
    struct rank<t[n]> : integral_constant<size_t, rank<t>::value + 1>
    {
    };

    template <class t>
    inline constexpr size_t rank_v = rank<t>::value;

    template <class t, unsigned i = 0>
    struct extent : integral_constant<size_t, 0>
    {
    };

    template <class t>
    struct extent<t[], 0> : integral_constant<size_t, 0>
    {
    };

    template <class t, unsigned i>
    struct extent<t[], i> : extent<t, i - 1>
    {
    };

    template <class t, size_t n>
    struct extent<t[n], 0> : integral_constant<size_t, n>
    {
    };

    template <class t, size_t n, unsigned i>
    struct extent<t[n], i> : extent<t, i - 1>
    {
    };

    template <class t, unsigned i = 0>
    inline constexpr size_t extent_v = extent<t, i>::value;

    template <class t>
    struct decay
    {
        using u = remove_reference_t<t>;
        using type = conditional_t<
            is_array_v<u>,
            add_pointer_t<remove_extent_t<u>>,
            conditional_t<is_function_v<u>, add_pointer_t<u>, remove_cv_t<u>>
        >;
    };

    template <class t>
    using decay_t = typename decay<t>::type;
}

namespace luna::traits_detail
{
    template <class t, class src>
    struct copy_cv_impl
    {
        using type = t;
    };

    template <class t, class src>
    struct copy_cv_impl<t, src const>
    {
        using type = t const;
    };

    template <class t, class src>
    struct copy_cv_impl<t, src volatile>
    {
        using type = t volatile;
    };

    template <class t, class src>
    struct copy_cv_impl<t, src const volatile>
    {
        using type = t const volatile;
    };

    template <class t>
    struct make_signed_base
    {
        using type = t;
    };

    template <>
    struct make_signed_base<char>
    {
        using type = signed char;
    };
    template <>
    struct make_signed_base<unsigned char>
    {
        using type = signed char;
    };
    template <>
    struct make_signed_base<unsigned short>
    {
        using type = short;
    };
    template <>
    struct make_signed_base<unsigned int>
    {
        using type = int;
    };
    template <>
    struct make_signed_base<unsigned long>
    {
        using type = long;
    };
    template <>
    struct make_signed_base<unsigned long long>
    {
        using type = long long;
    };
    template <>
    struct make_signed_base<char8_t>
    {
        using type = signed char;
    };
    template <>
    struct make_signed_base<char16_t>
    {
        using type = short;
    };
    template <>
    struct make_signed_base<char32_t>
    {
        using type = int;
    };
    template <>
    struct make_signed_base<wchar_t>
    {
        using type = std::conditional_t<sizeof(wchar_t) == 4, int, short>;
    };

    template <class t>
    struct make_unsigned_base
    {
        using type = t;
    };

    template <>
    struct make_unsigned_base<char>
    {
        using type = unsigned char;
    };
    template <>
    struct make_unsigned_base<signed char>
    {
        using type = unsigned char;
    };
    template <>
    struct make_unsigned_base<short>
    {
        using type = unsigned short;
    };
    template <>
    struct make_unsigned_base<int>
    {
        using type = unsigned int;
    };
    template <>
    struct make_unsigned_base<long>
    {
        using type = unsigned long;
    };
    template <>
    struct make_unsigned_base<long long>
    {
        using type = unsigned long long;
    };
    template <>
    struct make_unsigned_base<char8_t>
    {
        using type = unsigned char;
    };
    template <>
    struct make_unsigned_base<char16_t>
    {
        using type = unsigned short;
    };
    template <>
    struct make_unsigned_base<char32_t>
    {
        using type = unsigned int;
    };
    template <>
    struct make_unsigned_base<wchar_t>
    {
        using type = std::conditional_t<sizeof(wchar_t) == 4, unsigned int, unsigned short>;
    };

    template <class t>
    struct enum_underlying_size
    {
        using type = std::conditional_t<
            sizeof(t) == 1,
            std::conditional_t<std::is_convertible_v<t, int> && (t(-1) < t(0)), signed char, unsigned char>,
            std::conditional_t<
                sizeof(t) == 2,
                std::conditional_t<(t(-1) < t(0)), short, unsigned short>,
                std::conditional_t<
                    sizeof(t) == 4,
                    std::conditional_t<(t(-1) < t(0)), int, unsigned int>,
                    std::conditional_t<(t(-1) < t(0)), long long, unsigned long long>
                >
            >
        >;
    };
}

export namespace std
{
    template <class t>
    struct make_signed
    {
        using base_t = std::conditional_t<
            is_enum_v<remove_cv_t<t>>,
            typename luna::traits_detail::enum_underlying_size<remove_cv_t<t>>::type,
            remove_cv_t<t>
        >;
        using type = typename luna::traits_detail::copy_cv_impl<
            typename luna::traits_detail::make_signed_base<base_t>::type,
            t
        >::type;
    };

    template <class t>
    using make_signed_t = typename make_signed<t>::type;

    template <class t>
    struct make_unsigned
    {
        using base_t = std::conditional_t<
            is_enum_v<remove_cv_t<t>>,
            typename luna::traits_detail::enum_underlying_size<remove_cv_t<t>>::type,
            remove_cv_t<t>
        >;
        using type = typename luna::traits_detail::copy_cv_impl<
            typename luna::traits_detail::make_unsigned_base<base_t>::type,
            t
        >::type;
    };

    template <class t>
    using make_unsigned_t = typename make_unsigned<t>::type;

    template <class t, bool = is_enum_v<t>>
    struct underlying_type
    {
    };

    template <class t>
    struct underlying_type<t, true>
    {
        using type = typename luna::traits_detail::enum_underlying_size<t>::type;
    };

    template <class t>
    using underlying_type_t = typename underlying_type<t>::type;

    template <size_t len, size_t align = alignof(max_align_t)>
    struct aligned_storage
    {
        struct type
        {
            alignas(align) unsigned char data[len];
        };
    };

    template <size_t len, size_t align = alignof(max_align_t)>
    using aligned_storage_t = typename aligned_storage<len, align>::type;
}

namespace luna::traits_detail
{
    template <class... rest_t>
    [[nodiscard]] constexpr auto max_val(size_t first, rest_t... rest) noexcept -> size_t
    {
        size_t res = first;
        ((res = rest > res ? rest : res), ...);
        return res;
    }
}

export namespace std
{
    template <size_t len, class... types>
    struct aligned_union
    {
        static constexpr size_t alignment_value = luna::traits_detail::max_val(1, alignof(types)...);

        struct type
        {
            alignas(alignment_value) unsigned char data[luna::traits_detail::max_val(len, sizeof(types)...)];
        };
    };

    template <size_t len, class... types>
    using aligned_union_t = typename aligned_union<len, types...>::type;

    template <class... t>
    struct common_type;

    template <>
    struct common_type<>
    {
    };

    template <class t>
    struct common_type<t> : common_type<t, t>
    {
    };
}

namespace luna::traits_detail
{
    template <class t1, class t2>
    using cond_type = decltype(false ? std::declval<t1>() : std::declval<t2>());

    template <class t1, class t2, class = void>
    struct common_type2_impl
    {
    };

    template <class t1, class t2>
    struct common_type2_impl<t1, t2, std::void_t<cond_type<t1, t2>>>
    {
        using type = std::decay_t<cond_type<t1, t2>>;
    };

    template <class t1, class t2, class d1 = std::decay_t<t1>, class d2 = std::decay_t<t2>>
    struct common_type2 : std::common_type<d1, d2>
    {
    };

    template <class t1, class t2>
    struct common_type2<t1, t2, t1, t2> : common_type2_impl<t1, t2>
    {
    };

    template <class always_void, class t1, class t2, class... rest>
    struct common_type_multi
    {
    };

    template <class t1, class t2, class... rest>
    struct common_type_multi<std::void_t<typename std::common_type<t1, t2>::type>, t1, t2, rest...>
        : std::common_type<typename std::common_type<t1, t2>::type, rest...>
    {
    };
}

export namespace std
{
    template <class t1, class t2>
    struct common_type<t1, t2> : luna::traits_detail::common_type2<t1, t2>
    {
    };

    template <class t1, class t2, class... rest>
    struct common_type<t1, t2, rest...> : luna::traits_detail::common_type_multi<void, t1, t2, rest...>
    {
    };

    template <class... t>
    using common_type_t = typename common_type<t...>::type;

    template <class t, class u, template <class> class t_qual, template <class> class u_qual>
    struct basic_common_reference
    {
    };

    template <class... t>
    struct common_reference;

    template <>
    struct common_reference<>
    {
    };

    template <class t>
    struct common_reference<t>
    {
        using type = t;
    };
}

namespace luna::traits_detail
{
    template <class t>
    struct xref_helper
    {
        template <class u>
        using apply = typename copy_cv_impl<u, t>::type;
    };

    template <class t>
    struct xref_helper<t&>
    {
        template <class u>
        using apply = typename copy_cv_impl<u, t>::type&;
    };

    template <class t>
    struct xref_helper<t&&>
    {
        template <class u>
        using apply = typename copy_cv_impl<u, t>::type&&;
    };

    template <class t, class u>
    using copy_cvref_t = typename xref_helper<u>::template apply<t>;

    template <class x, class y>
    using simple_common_ref_res = cond_type<
        typename copy_cv_impl<x, y>::type&,
        typename copy_cv_impl<y, x>::type&
    >;

    template <class t, class u, class = void>
    struct common_ref2_impl
    {
    };

    template <class t, class u>
    struct common_ref2_impl<t, u, std::void_t<cond_type<t, u>>>
    {
        using type = cond_type<t, u>;
    };

    template <class t, class u>
    struct common_ref2 : common_ref2_impl<t, u>
    {
    };

    template <class x, class y>
    struct common_ref2<x&, y&> : common_ref2_impl<x&, y&>
    {
    };

    template <class x, class y>
    struct common_ref2<x&&, y&&>
    {
        using c_t = std::remove_reference_t<typename common_ref2_impl<x&, y&>::type>&&;
        using type = c_t;
    };

    template <class x, class y>
    struct common_ref2<x&, y&&> : common_ref2_impl<x&, y const&>
    {
    };

    template <class x, class y>
    struct common_ref2<x&&, y&> : common_ref2_impl<x const&, y&>
    {
    };

    template <class t, class u, class = void>
    struct common_ref_fallback : std::common_type<t, u>
    {
    };

    template <class t, class u>
    struct common_ref_fallback<t, u, std::void_t<typename common_ref2<t, u>::type>>
    {
        using type = typename common_ref2<t, u>::type;
    };

    template <class always_void, class t1, class t2, class... rest>
    struct common_ref_multi
    {
    };

    template <class t1, class t2, class... rest>
    struct common_ref_multi<std::void_t<typename std::common_reference<t1, t2>::type>, t1, t2, rest...>
        : std::common_reference<typename std::common_reference<t1, t2>::type, rest...>
    {
    };
}

export namespace std
{
    template <class t, class u>
    struct common_reference<t, u> : luna::traits_detail::common_ref_fallback<t, u>
    {
    };

    template <class t1, class t2, class... rest>
    struct common_reference<t1, t2, rest...> : luna::traits_detail::common_ref_multi<void, t1, t2, rest...>
    {
    };

    template <class... t>
    using common_reference_t = typename common_reference<t...>::type;

    template <class t>
    class reference_wrapper;
}

namespace luna::traits_detail
{
    template <class t>
    struct is_ref_wrap : std::false_type
    {
    };

    template <class t>
    struct is_ref_wrap<std::reference_wrapper<t>> : std::true_type
    {
    };

    template <class fn, class... args>
    constexpr auto invoke_impl(fn&& f, args&&... a) noexcept(
        noexcept(static_cast<fn&&>(f)(static_cast<args&&>(a)...))
    ) -> decltype(static_cast<fn&&>(f)(static_cast<args&&>(a)...))
    {
        return static_cast<fn&&>(f)(static_cast<args&&>(a)...);
    }

    template <class base, class t, class derived, class... args>
        requires std::is_function_v<t> && std::is_base_of_v<base, std::remove_cvref_t<derived>>
    constexpr auto invoke_impl(t base::* pmf, derived&& obj, args&&... a) noexcept(
        noexcept((static_cast<derived&&>(obj).*pmf)(static_cast<args&&>(a)...))
    ) -> decltype((static_cast<derived&&>(obj).*pmf)(static_cast<args&&>(a)...))
    {
        return (static_cast<derived&&>(obj).*pmf)(static_cast<args&&>(a)...);
    }

    template <class base, class t, class wrap, class... args>
        requires std::is_function_v<t> && is_ref_wrap<std::remove_cvref_t<wrap>>::value
    constexpr auto invoke_impl(t base::* pmf, wrap&& w, args&&... a) noexcept(
        noexcept((w.get().*pmf)(static_cast<args&&>(a)...))
    ) -> decltype((w.get().*pmf)(static_cast<args&&>(a)...))
    {
        return (w.get().*pmf)(static_cast<args&&>(a)...);
    }

    template <class base, class t, class ptr, class... args>
        requires std::is_function_v<t>
            && (!std::is_base_of_v<base, std::remove_cvref_t<ptr>>)
            && (!is_ref_wrap<std::remove_cvref_t<ptr>>::value)
    constexpr auto invoke_impl(t base::* pmf, ptr&& p, args&&... a) noexcept(
        noexcept(((*static_cast<ptr&&>(p)).*pmf)(static_cast<args&&>(a)...))
    ) -> decltype(((*static_cast<ptr&&>(p)).*pmf)(static_cast<args&&>(a)...))
    {
        return ((*static_cast<ptr&&>(p)).*pmf)(static_cast<args&&>(a)...);
    }

    template <class base, class t, class derived>
        requires (!std::is_function_v<t>) && std::is_base_of_v<base, std::remove_cvref_t<derived>>
    constexpr auto invoke_impl(t base::* pmd, derived&& obj) noexcept(
        noexcept(static_cast<derived&&>(obj).*pmd)
    ) -> decltype(static_cast<derived&&>(obj).*pmd)
    {
        return static_cast<derived&&>(obj).*pmd;
    }

    template <class base, class t, class wrap>
        requires (!std::is_function_v<t>) && is_ref_wrap<std::remove_cvref_t<wrap>>::value
    constexpr auto invoke_impl(t base::* pmd, wrap&& w) noexcept(noexcept(w.get().*pmd))
        -> decltype(w.get().*pmd)
    {
        return w.get().*pmd;
    }

    template <class base, class t, class ptr>
        requires (!std::is_function_v<t>)
            && (!std::is_base_of_v<base, std::remove_cvref_t<ptr>>)
            && (!is_ref_wrap<std::remove_cvref_t<ptr>>::value)
    constexpr auto invoke_impl(t base::* pmd, ptr&& p) noexcept(
        noexcept((*static_cast<ptr&&>(p)).*pmd)
    ) -> decltype((*static_cast<ptr&&>(p)).*pmd)
    {
        return (*static_cast<ptr&&>(p)).*pmd;
    }

    template <bool ok, class r, bool nt>
    struct invoke_meta_ok
    {
        static constexpr bool invocable = ok;
        static constexpr bool nothrow = ok && nt;
    };

    template <class r, bool nt>
    struct invoke_meta_ok<true, r, nt>
    {
        using type = r;
        static constexpr bool invocable = true;
        static constexpr bool nothrow = nt;
    };

    template <class... ps>
    struct type_list
    {
    };

    template <class param_list, class arg_list>
    struct invoke_args_convertible : std::false_type
    {
    };

    template <>
    struct invoke_args_convertible<type_list<>, type_list<>> : std::true_type
    {
    };

    template <class p0, class... ps, class a0, class... as>
    struct invoke_args_convertible<type_list<p0, ps...>, type_list<a0, as...>>
        : std::bool_constant<
            std::is_convertible_v<a0, p0>
            && invoke_args_convertible<type_list<ps...>, type_list<as...>>::value
        >
    {
    };

    template <class param_list, class arg_list>
    struct invoke_args_nothrow_convertible : std::false_type
    {
    };

    template <>
    struct invoke_args_nothrow_convertible<type_list<>, type_list<>> : std::true_type
    {
    };

    template <class p0, class... ps, class a0, class... as>
    struct invoke_args_nothrow_convertible<type_list<p0, ps...>, type_list<a0, as...>>
        : std::bool_constant<
            std::is_nothrow_convertible_v<a0, p0>
            && invoke_args_nothrow_convertible<type_list<ps...>, type_list<as...>>::value
        >
    {
    };

    template <class fn, class... args>
    struct invoke_fn_traits
    {
        static constexpr bool matched = false;
        static constexpr bool invocable = false;
        static constexpr bool nothrow = false;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r (*)(ps...), args...>
        : invoke_meta_ok<invoke_args_convertible<type_list<ps...>, type_list<args...>>::value, r, false>
    {
        static constexpr bool matched = true;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r (*)(ps...) noexcept, args...>
        : invoke_meta_ok<
            invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            invoke_args_nothrow_convertible<type_list<ps...>, type_list<args...>>::value
        >
    {
        static constexpr bool matched = true;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r (&)(ps...), args...>
        : invoke_meta_ok<invoke_args_convertible<type_list<ps...>, type_list<args...>>::value, r, false>
    {
        static constexpr bool matched = true;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r (&)(ps...) noexcept, args...>
        : invoke_meta_ok<
            invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            invoke_args_nothrow_convertible<type_list<ps...>, type_list<args...>>::value
        >
    {
        static constexpr bool matched = true;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r(ps...), args...>
        : invoke_meta_ok<invoke_args_convertible<type_list<ps...>, type_list<args...>>::value, r, false>
    {
        static constexpr bool matched = true;
    };

    template <class r, class... ps, class... args>
    struct invoke_fn_traits<r(ps...) noexcept, args...>
        : invoke_meta_ok<
            invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            invoke_args_nothrow_convertible<type_list<ps...>, type_list<args...>>::value
        >
    {
        static constexpr bool matched = true;
    };

    template <class obj, class base>
    inline constexpr bool invoke_obj_match_v =
        std::is_base_of_v<base, std::remove_cvref_t<obj>>
        || is_ref_wrap<std::remove_cvref_t<obj>>::value
        || (std::is_pointer_v<std::remove_cvref_t<obj>>
            && std::is_base_of_v<base, std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<obj>>>>);

    template <class r, class base, class... ps, class obj, class... args>
    struct invoke_fn_traits<r (base::*)(ps...), obj, args...>
        : invoke_meta_ok<
            invoke_obj_match_v<obj, base>
                && invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            false
        >
    {
        static constexpr bool matched = true;
    };

    template <class r, class base, class... ps, class obj, class... args>
    struct invoke_fn_traits<r (base::*)(ps...) const, obj, args...>
        : invoke_meta_ok<
            invoke_obj_match_v<obj, base>
                && invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            false
        >
    {
        static constexpr bool matched = true;
    };

    template <class r, class base, class... ps, class obj, class... args>
    struct invoke_fn_traits<r (base::*)(ps...) noexcept, obj, args...>
        : invoke_meta_ok<
            invoke_obj_match_v<obj, base>
                && invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            invoke_args_nothrow_convertible<type_list<ps...>, type_list<args...>>::value
        >
    {
        static constexpr bool matched = true;
    };

    template <class r, class base, class... ps, class obj, class... args>
    struct invoke_fn_traits<r (base::*)(ps...) const noexcept, obj, args...>
        : invoke_meta_ok<
            invoke_obj_match_v<obj, base>
                && invoke_args_convertible<type_list<ps...>, type_list<args...>>::value,
            r,
            invoke_args_nothrow_convertible<type_list<ps...>, type_list<args...>>::value
        >
    {
        static constexpr bool matched = true;
    };

    template <class t, class base, class obj>
    struct invoke_fn_traits<t base::*, obj>
        : invoke_meta_ok<invoke_obj_match_v<obj, base>, t&, true>
    {
        static constexpr bool matched = true;
    };

    template <class always_void, class fn, class... args>
    struct invoke_res_fallback
    {
        static constexpr bool invocable = false;
        static constexpr bool nothrow = false;
    };

    template <class fn, class... args>
    struct invoke_res_fallback<
        std::void_t<decltype(invoke_impl(std::declval<fn>(), std::declval<args>()...))>,
        fn,
        args...>
    {
        using type = decltype(invoke_impl(std::declval<fn>(), std::declval<args>()...));
        static constexpr bool invocable = true;
        static constexpr bool nothrow = false;
    };

    template <bool matched, class fn, class... args>
    struct invoke_res_dispatch : invoke_res_fallback<void, fn, args...>
    {
    };

    template <class fn, class... args>
    struct invoke_res_dispatch<true, fn, args...> : invoke_fn_traits<std::remove_cvref_t<fn>, args...>
    {
    };

    template <class always_void, class fn, class... args>
    struct invoke_res_impl
        : invoke_res_dispatch<invoke_fn_traits<std::remove_cvref_t<fn>, args...>::matched, fn, args...>
    {
    };
}

export namespace std
{
    template <class fn, class... args>
    struct invoke_result : luna::traits_detail::invoke_res_impl<void, fn, args...>
    {
    };

    template <class fn, class... args>
    using invoke_result_t = typename invoke_result<fn, args...>::type;

    template <class fn, class... args>
    inline constexpr bool is_invocable_v =
        luna::traits_detail::invoke_res_impl<void, fn, args...>::invocable;

    template <class fn, class... args>
    struct is_invocable : bool_constant<is_invocable_v<fn, args...>>
    {
    };

    template <class r, class fn, class... args>
    inline constexpr bool is_invocable_r_v =
        is_invocable_v<fn, args...>
        && (is_void_v<r> || is_convertible_v<invoke_result_t<fn, args...>, r>);

    template <class r, class fn, class... args>
    struct is_invocable_r : bool_constant<is_invocable_r_v<r, fn, args...>>
    {
    };

    template <class fn, class... args>
    inline constexpr bool is_nothrow_invocable_v =
        luna::traits_detail::invoke_res_impl<void, fn, args...>::nothrow;


    template <class fn, class... args>
    struct is_nothrow_invocable : bool_constant<is_nothrow_invocable_v<fn, args...>>
    {
    };

    template <class r, class fn, class... args>
    struct is_nothrow_invocable_r : bool_constant<
        is_nothrow_invocable_v<fn, args...>
        && (is_void_v<r> || is_nothrow_convertible_v<invoke_result_t<fn, args...>, r>)
    >
    {
    };

    template <class r, class fn, class... args>
    inline constexpr bool is_nothrow_invocable_r_v = is_nothrow_invocable_r<r, fn, args...>::value;

    template <class t>
    class reference_wrapper
    {
      public:

        using type = t;

        template <class u>
            requires (!is_same_v<remove_cvref_t<u>, reference_wrapper>)
                && requires(u&& val)
                {
                    static_cast<t&>(static_cast<u&&>(val));
                }
        constexpr reference_wrapper(u&& val) noexcept(
            noexcept(static_cast<t&>(static_cast<u&&>(val)))
        )
            : ptr_(__builtin_addressof(static_cast<t&>(static_cast<u&&>(val))))
        {
        }

        reference_wrapper(reference_wrapper const&) noexcept = default;
        auto operator=(reference_wrapper const&) noexcept -> reference_wrapper& = default;

        [[nodiscard]] constexpr operator t&() const noexcept
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto get() const noexcept -> t&
        {
            return *ptr_;
        }

        template <class... args>
        constexpr auto operator()(args&&... a) const noexcept(
            is_nothrow_invocable_v<t&, args...>
        ) -> invoke_result_t<t&, args...>
        {
            return luna::traits_detail::invoke_impl(*ptr_, static_cast<args&&>(a)...);
        }

      private:

        t* ptr_ = nullptr;
    };

    template <class t>
    reference_wrapper(t&) -> reference_wrapper<t>;

    template <class t>
    struct unwrap_reference
    {
        using type = t;
    };

    template <class t>
    struct unwrap_reference<reference_wrapper<t>>
    {
        using type = t&;
    };

    template <class t>
    using unwrap_reference_t = typename unwrap_reference<t>::type;

    template <class t>
    struct unwrap_ref_decay : unwrap_reference<decay_t<t>>
    {
    };

    template <class t>
    using unwrap_ref_decay_t = typename unwrap_ref_decay<t>::type;

    template <class t>
    struct is_swappable;

    template <class t>
    struct is_nothrow_swappable;

    template <class t, class u>
    struct is_swappable_with : bool_constant<is_same_v<remove_cvref_t<t>, remove_cvref_t<u>>
        && is_lvalue_reference_v<t>
        && is_lvalue_reference_v<u>
        && is_move_constructible_v<remove_reference_t<t>>
        && is_move_assignable_v<remove_reference_t<t>>>
    {
    };

    template <class t, class u>
    inline constexpr bool is_swappable_with_v = is_swappable_with<t, u>::value;

    template <class t>
    struct is_swappable : bool_constant<
        is_move_constructible_v<t> && is_move_assignable_v<t>
    >
    {
    };

    template <class t, size_t n>
    struct is_swappable<t[n]> : is_swappable<t>
    {
    };

    template <class t>
    inline constexpr bool is_swappable_v = is_swappable<t>::value;

    template <class t, class u>
    struct is_nothrow_swappable_with : bool_constant<
        is_swappable_with_v<t, u>
        && is_nothrow_move_constructible_v<remove_reference_t<t>>
        && is_nothrow_move_assignable_v<remove_reference_t<t>>
    >
    {
    };

    template <class t, class u>
    inline constexpr bool is_nothrow_swappable_with_v = is_nothrow_swappable_with<t, u>::value;

    template <class t>
    struct is_nothrow_swappable : bool_constant<
        is_nothrow_move_constructible_v<t> && is_nothrow_move_assignable_v<t>
    >
    {
    };

    template <class t, size_t n>
    struct is_nothrow_swappable<t[n]> : is_nothrow_swappable<t>
    {
    };

    template <class t>
    inline constexpr bool is_nothrow_swappable_v = is_nothrow_swappable<t>::value;

    [[nodiscard]] constexpr auto is_constant_evaluated() noexcept -> bool
    {
        if consteval
        {
            return true;
        }
        return false;
    }

    template <class t>
    [[nodiscard]] consteval auto is_within_lifetime(t const* ptr) noexcept -> bool
    {
        return ptr != nullptr;
    }
}

export namespace std
{
    template <class derived, class base>
    concept derived_from =
        is_base_of_v<base, derived>
        && is_convertible_v<derived const volatile*, base const volatile*>;

    template <class from, class to>
    concept convertible_to = is_convertible_v<from, to> && requires
    {
        static_cast<to>(declval<from>());
    };

    template <class t, class u>
    concept common_reference_with =
        same_as<common_reference_t<t, u>, common_reference_t<u, t>>
        && convertible_to<t, common_reference_t<t, u>>
        && convertible_to<u, common_reference_t<t, u>>;

    template <class t, class u>
    concept common_with =
        same_as<common_type_t<t, u>, common_type_t<u, t>>
        && requires
        {
            static_cast<common_type_t<t, u>>(declval<t>());
            static_cast<common_type_t<t, u>>(declval<u>());
        }
        && common_reference_with<add_lvalue_reference_t<t const>, add_lvalue_reference_t<u const>>
        && common_reference_with<
            add_lvalue_reference_t<common_type_t<t, u>>,
            common_reference_t<add_lvalue_reference_t<t const>, add_lvalue_reference_t<u const>>
        >;

    template <class t>
    concept integral = is_integral_v<t>;

    template <class t>
    concept signed_integral = integral<t> && is_signed_v<t>;

    template <class t>
    concept unsigned_integral = integral<t> && !signed_integral<t>;

    template <class t>
    concept floating_point = is_floating_point_v<t>;

    template <class lhs, class rhs>
    concept assignable_from =
        is_lvalue_reference_v<lhs>
        && common_reference_with<remove_reference_t<lhs> const&, remove_reference_t<rhs> const&>
        && requires(lhs l, rhs&& r)
        {
            {
                l = static_cast<rhs&&>(r)
            } -> same_as<lhs>;
        };

    template <class t>
    concept swappable = is_swappable_v<remove_reference_t<t>> && is_lvalue_reference_v<t&>;

    template <class t, class u>
    concept swappable_with =
        common_reference_with<t, u>
        && is_swappable_with_v<t, t>
        && is_swappable_with_v<u, u>
        && is_swappable_with_v<t, u>;

    template <class t>
    concept destructible = is_nothrow_destructible_v<t>;

    template <class t, class... args>
    concept constructible_from = destructible<t> && is_constructible_v<t, args...>;

    template <class t>
    concept default_initializable = constructible_from<t> && requires
    {
        t();
        ::new (static_cast<void*>(nullptr)) t;
    };

    template <class t>
    concept move_constructible = constructible_from<t, t> && convertible_to<t, t>;

    template <class t>
    concept copy_constructible =
        move_constructible<t>
        && constructible_from<t, t&> && convertible_to<t&, t>
        && constructible_from<t, t const&> && convertible_to<t const&, t>
        && constructible_from<t, t const> && convertible_to<t const, t>;

    template <class t>
    concept movable =
        is_object_v<t>
        && move_constructible<t>
        && assignable_from<t&, t>
        && swappable<t>;

    template <class t>
    concept copyable =
        copy_constructible<t>
        && movable<t>
        && assignable_from<t&, t&>
        && assignable_from<t&, t const&>
        && assignable_from<t&, t const>;

    template <class t>
    concept semiregular = copyable<t> && default_initializable<t>;

    template <class b>
    concept boolean_testable = convertible_to<b, bool> && requires(b&& val)
    {
        {
            !static_cast<b&&>(val)
        } -> convertible_to<bool>;
    };

    template <class t, class u>
    concept weakly_equality_comparable_with = requires(
        remove_reference_t<t> const& a,
        remove_reference_t<u> const& b
    )
    {
        {
            a == b
        } -> boolean_testable;
        {
            a != b
        } -> boolean_testable;
        {
            b == a
        } -> boolean_testable;
        {
            b != a
        } -> boolean_testable;
    };

    template <class t>
    concept equality_comparable = weakly_equality_comparable_with<t, t>;

    template <class t, class u>
    concept equality_comparable_with =
        equality_comparable<t>
        && equality_comparable<u>
        && common_reference_with<remove_reference_t<t> const&, remove_reference_t<u> const&>
        && equality_comparable<common_reference_t<remove_reference_t<t> const&, remove_reference_t<u> const&>>
        && weakly_equality_comparable_with<t, u>;

    template <class t, class u>
    concept partially_ordered_with = requires(
        remove_reference_t<t> const& a,
        remove_reference_t<u> const& b
    )
    {
        {
            a < b
        } -> boolean_testable;
        {
            a > b
        } -> boolean_testable;
        {
            a <= b
        } -> boolean_testable;
        {
            a >= b
        } -> boolean_testable;
        {
            b < a
        } -> boolean_testable;
        {
            b > a
        } -> boolean_testable;
        {
            b <= a
        } -> boolean_testable;
        {
            b >= a
        } -> boolean_testable;
    };

    template <class t>
    concept totally_ordered = equality_comparable<t> && partially_ordered_with<t, t>;

    template <class t, class u>
    concept totally_ordered_with =
        totally_ordered<t>
        && totally_ordered<u>
        && equality_comparable_with<t, u>
        && totally_ordered<common_reference_t<remove_reference_t<t> const&, remove_reference_t<u> const&>>
        && partially_ordered_with<t, u>;

    template <class t>
    concept regular = semiregular<t> && equality_comparable<t>;

    template <class fn, class... args>
    concept invocable = requires(fn&& f, args&&... a)
    {
        luna::traits_detail::invoke_impl(static_cast<fn&&>(f), static_cast<args&&>(a)...);
    };

    template <class fn, class... args>
    concept regular_invocable = invocable<fn, args...>;

    template <class fn, class... args>
    concept predicate = regular_invocable<fn, args...> && boolean_testable<invoke_result_t<fn, args...>>;

    template <class r, class t, class u>
    concept relation =
        predicate<r, t, t>
        && predicate<r, u, u>
        && predicate<r, t, u>
        && predicate<r, u, t>;

    template <class r, class t, class u>
    concept equivalence_relation = relation<r, t, u>;

    template <class r, class t, class u>
    concept strict_weak_order = relation<r, t, u>;
}

export namespace std
{
    struct partial_ordering
    {
        signed char value_ = 0;

        constexpr partial_ordering() noexcept = default;

        constexpr explicit partial_ordering(signed char v) noexcept
            : value_(v)
        {
        }

        static partial_ordering const less;
        static partial_ordering const equivalent;
        static partial_ordering const greater;
        static partial_ordering const unordered;

        [[nodiscard]] constexpr auto operator==(partial_ordering const&) const noexcept -> bool = default;

        [[nodiscard]] constexpr auto operator==(nullptr_t) const noexcept -> bool
        {
            return value_ == 0;
        }

        [[nodiscard]] constexpr auto operator==(int z) const noexcept -> bool
        {
            return z == 0 && value_ == 0;
        }

        [[nodiscard]] constexpr auto operator<(int z) const noexcept -> bool
        {
            return z == 0 && value_ == -1;
        }

        [[nodiscard]] constexpr auto operator>(int z) const noexcept -> bool
        {
            return z == 0 && value_ == 1;
        }

        [[nodiscard]] constexpr auto operator<=(int z) const noexcept -> bool
        {
            return z == 0 && (value_ == -1 || value_ == 0);
        }

        [[nodiscard]] constexpr auto operator>=(int z) const noexcept -> bool
        {
            return z == 0 && (value_ == 1 || value_ == 0);
        }

        [[nodiscard]] constexpr auto operator<=>(int) const noexcept -> partial_ordering
        {
            return *this;
        }
    };

    inline constexpr partial_ordering partial_ordering::less = partial_ordering(-1);
    inline constexpr partial_ordering partial_ordering::equivalent = partial_ordering(0);
    inline constexpr partial_ordering partial_ordering::greater = partial_ordering(1);
    inline constexpr partial_ordering partial_ordering::unordered = partial_ordering(-128);

    [[nodiscard]] constexpr auto operator<(int z, partial_ordering v) noexcept -> bool
    {
        return v > z;
    }

    [[nodiscard]] constexpr auto operator>(int z, partial_ordering v) noexcept -> bool
    {
        return v < z;
    }

    [[nodiscard]] constexpr auto operator<=(int z, partial_ordering v) noexcept -> bool
    {
        return v >= z;
    }

    [[nodiscard]] constexpr auto operator>=(int z, partial_ordering v) noexcept -> bool
    {
        return v <= z;
    }

    struct weak_ordering
    {
        signed char value_ = 0;

        constexpr weak_ordering() noexcept = default;

        constexpr explicit weak_ordering(signed char v) noexcept
            : value_(v)
        {
        }

        static weak_ordering const less;
        static weak_ordering const equivalent;
        static weak_ordering const greater;

        [[nodiscard]] constexpr operator partial_ordering() const noexcept
        {
            if (value_ < 0)
            {
                return partial_ordering::less;
            }
            if (value_ > 0)
            {
                return partial_ordering::greater;
            }
            return partial_ordering::equivalent;
        }

        [[nodiscard]] constexpr auto operator==(weak_ordering const&) const noexcept -> bool = default;

        [[nodiscard]] constexpr auto operator==(int z) const noexcept -> bool
        {
            return z == 0 && value_ == 0;
        }

        [[nodiscard]] constexpr auto operator<(int z) const noexcept -> bool
        {
            return z == 0 && value_ < 0;
        }

        [[nodiscard]] constexpr auto operator>(int z) const noexcept -> bool
        {
            return z == 0 && value_ > 0;
        }

        [[nodiscard]] constexpr auto operator<=(int z) const noexcept -> bool
        {
            return z == 0 && value_ <= 0;
        }

        [[nodiscard]] constexpr auto operator>=(int z) const noexcept -> bool
        {
            return z == 0 && value_ >= 0;
        }

        [[nodiscard]] constexpr auto operator<=>(int) const noexcept -> weak_ordering
        {
            return *this;
        }
    };

    inline constexpr weak_ordering weak_ordering::less = weak_ordering(-1);
    inline constexpr weak_ordering weak_ordering::equivalent = weak_ordering(0);
    inline constexpr weak_ordering weak_ordering::greater = weak_ordering(1);

    [[nodiscard]] constexpr auto operator<(int z, weak_ordering v) noexcept -> bool
    {
        return v > z;
    }

    [[nodiscard]] constexpr auto operator>(int z, weak_ordering v) noexcept -> bool
    {
        return v < z;
    }

    [[nodiscard]] constexpr auto operator<=(int z, weak_ordering v) noexcept -> bool
    {
        return v >= z;
    }

    [[nodiscard]] constexpr auto operator>=(int z, weak_ordering v) noexcept -> bool
    {
        return v <= z;
    }

    struct strong_ordering
    {
        signed char value_ = 0;

        constexpr strong_ordering() noexcept = default;

        constexpr explicit strong_ordering(signed char v) noexcept
            : value_(v)
        {
        }

        static strong_ordering const less;
        static strong_ordering const equal;
        static strong_ordering const equivalent;
        static strong_ordering const greater;

        [[nodiscard]] constexpr operator partial_ordering() const noexcept
        {
            if (value_ < 0)
            {
                return partial_ordering::less;
            }
            if (value_ > 0)
            {
                return partial_ordering::greater;
            }
            return partial_ordering::equivalent;
        }

        [[nodiscard]] constexpr operator weak_ordering() const noexcept
        {
            if (value_ < 0)
            {
                return weak_ordering::less;
            }
            if (value_ > 0)
            {
                return weak_ordering::greater;
            }
            return weak_ordering::equivalent;
        }

        [[nodiscard]] constexpr auto operator==(strong_ordering const&) const noexcept -> bool = default;

        [[nodiscard]] constexpr auto operator==(int z) const noexcept -> bool
        {
            return z == 0 && value_ == 0;
        }

        [[nodiscard]] constexpr auto operator<(int z) const noexcept -> bool
        {
            return z == 0 && value_ < 0;
        }

        [[nodiscard]] constexpr auto operator>(int z) const noexcept -> bool
        {
            return z == 0 && value_ > 0;
        }

        [[nodiscard]] constexpr auto operator<=(int z) const noexcept -> bool
        {
            return z == 0 && value_ <= 0;
        }

        [[nodiscard]] constexpr auto operator>=(int z) const noexcept -> bool
        {
            return z == 0 && value_ >= 0;
        }

        [[nodiscard]] constexpr auto operator<=>(int) const noexcept -> strong_ordering
        {
            return *this;
        }
    };

    inline constexpr strong_ordering strong_ordering::less = strong_ordering(-1);
    inline constexpr strong_ordering strong_ordering::equal = strong_ordering(0);
    inline constexpr strong_ordering strong_ordering::equivalent = strong_ordering(0);
    inline constexpr strong_ordering strong_ordering::greater = strong_ordering(1);

    [[nodiscard]] constexpr auto operator<(int z, strong_ordering v) noexcept -> bool
    {
        return v > z;
    }

    [[nodiscard]] constexpr auto operator>(int z, strong_ordering v) noexcept -> bool
    {
        return v < z;
    }

    [[nodiscard]] constexpr auto operator<=(int z, strong_ordering v) noexcept -> bool
    {
        return v >= z;
    }

    [[nodiscard]] constexpr auto operator>=(int z, strong_ordering v) noexcept -> bool
    {
        return v <= z;
    }

    [[nodiscard]] constexpr auto is_eq(partial_ordering cmp) noexcept -> bool
    {
        return cmp == 0;
    }

    [[nodiscard]] constexpr auto is_neq(partial_ordering cmp) noexcept -> bool
    {
        return cmp != 0;
    }

    [[nodiscard]] constexpr auto is_lt(partial_ordering cmp) noexcept -> bool
    {
        return cmp < 0;
    }

    [[nodiscard]] constexpr auto is_lteq(partial_ordering cmp) noexcept -> bool
    {
        return cmp <= 0;
    }

    [[nodiscard]] constexpr auto is_gt(partial_ordering cmp) noexcept -> bool
    {
        return cmp > 0;
    }

    [[nodiscard]] constexpr auto is_gteq(partial_ordering cmp) noexcept -> bool
    {
        return cmp >= 0;
    }
}

namespace luna::traits_detail
{
    template <class... ts>
    struct common_cmp_cat
    {
        using type = void;
    };

    template <>
    struct common_cmp_cat<>
    {
        using type = std::strong_ordering;
    };

    template <class t>
    struct common_cmp_cat<t>
    {
        using type = std::conditional_t<
            std::is_same_v<t, std::partial_ordering>
            || std::is_same_v<t, std::weak_ordering>
            || std::is_same_v<t, std::strong_ordering>,
            t,
            void
        >;
    };

    template <class t1, class t2, class... rest>
    struct common_cmp_cat<t1, t2, rest...>
    {
        using c1 = typename common_cmp_cat<t1>::type;
        using c2 = typename common_cmp_cat<rest...>::type;
        using pair_t = std::conditional_t<
            std::is_void_v<c1> || std::is_void_v<typename common_cmp_cat<t2>::type>,
            void,
            std::conditional_t<
                std::is_same_v<c1, std::partial_ordering>
                || std::is_same_v<typename common_cmp_cat<t2>::type, std::partial_ordering>,
                std::partial_ordering,
                std::conditional_t<
                    std::is_same_v<c1, std::weak_ordering>
                    || std::is_same_v<typename common_cmp_cat<t2>::type, std::weak_ordering>,
                    std::weak_ordering,
                    std::strong_ordering
                >
            >
        >;
        using type = typename common_cmp_cat<pair_t, rest...>::type;
    };
}

export namespace std
{
    template <class... ts>
    struct common_comparison_category : luna::traits_detail::common_cmp_cat<ts...>
    {
    };

    template <class... ts>
    using common_comparison_category_t = typename common_comparison_category<ts...>::type;

    template <class t, class cat>
    concept compares_as = same_as<common_comparison_category_t<t, cat>, cat>;

    template <class t, class cat = partial_ordering>
    concept three_way_comparable =
        weakly_equality_comparable_with<t, t>
        && partially_ordered_with<t, t>
        && requires(remove_reference_t<t> const& a, remove_reference_t<t> const& b)
        {
            {
                a <=> b
            } -> compares_as<cat>;
        };

    template <class t, class u, class cat = partial_ordering>
    concept three_way_comparable_with =
        three_way_comparable<t, cat>
        && three_way_comparable<u, cat>
        && common_reference_with<remove_reference_t<t> const&, remove_reference_t<u> const&>
        && three_way_comparable<common_reference_t<remove_reference_t<t> const&, remove_reference_t<u> const&>, cat>
        && weakly_equality_comparable_with<t, u>
        && partially_ordered_with<t, u>
        && requires(remove_reference_t<t> const& a, remove_reference_t<u> const& b)
        {
            {
                a <=> b
            } -> compares_as<cat>;
            {
                b <=> a
            } -> compares_as<cat>;
        };

    struct compare_three_way
    {
        template <class t, class u>
            requires three_way_comparable_with<t, u>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const noexcept(
            noexcept(static_cast<t&&>(a) <=> static_cast<u&&>(b))
        )
        {
            return static_cast<t&&>(a) <=> static_cast<u&&>(b);
        }

        using is_transparent = void;
    };

    template <class t, class u = t>
    struct compare_three_way_result
    {
    };

    template <class t, class u>
        requires requires
        {
            declval<remove_reference_t<t> const&>() <=> declval<remove_reference_t<u> const&>();
        }
    struct compare_three_way_result<t, u>
    {
        using type = decltype(
            declval<remove_reference_t<t> const&>() <=> declval<remove_reference_t<u> const&>()
        );
    };

    template <class t, class u = t>
    using compare_three_way_result_t = typename compare_three_way_result<t, u>::type;

    struct strong_order_fn
    {
        template <class t, class u>
            requires same_as<decay_t<t>, decay_t<u>>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const noexcept -> strong_ordering
        {
            if (a < b)
            {
                return strong_ordering::less;
            }
            if (b < a)
            {
                return strong_ordering::greater;
            }
            return strong_ordering::equal;
        }
    };
    inline constexpr strong_order_fn strong_order = strong_order_fn();

    struct weak_order_fn
    {
        template <class t, class u>
            requires same_as<decay_t<t>, decay_t<u>>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const noexcept -> weak_ordering
        {
            if (a < b)
            {
                return weak_ordering::less;
            }
            if (b < a)
            {
                return weak_ordering::greater;
            }
            return weak_ordering::equivalent;
        }
    };
    inline constexpr weak_order_fn weak_order = weak_order_fn();

    struct partial_order_fn
    {
        template <class t, class u>
            requires same_as<decay_t<t>, decay_t<u>>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const noexcept -> partial_ordering
        {
            if (a < b)
            {
                return partial_ordering::less;
            }
            if (b < a)
            {
                return partial_ordering::greater;
            }
            if (a == b)
            {
                return partial_ordering::equivalent;
            }
            return partial_ordering::unordered;
        }
    };
    inline constexpr partial_order_fn partial_order = partial_order_fn();

    struct compare_strong_fallback_fn
    {
        template <class t, class u>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const -> strong_ordering
        {
            if constexpr (three_way_comparable_with<t, u, strong_ordering>)
            {
                return static_cast<t&&>(a) <=> static_cast<u&&>(b);
            }
            else
            {
                if (a == b)
                {
                    return strong_ordering::equal;
                }
                if (a < b)
                {
                    return strong_ordering::less;
                }
                return strong_ordering::greater;
            }
        }
    };
    inline constexpr compare_strong_fallback_fn compare_strong_order_fallback = compare_strong_fallback_fn();

    struct compare_weak_fallback_fn
    {
        template <class t, class u>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const -> weak_ordering
        {
            if constexpr (three_way_comparable_with<t, u, weak_ordering>)
            {
                return static_cast<t&&>(a) <=> static_cast<u&&>(b);
            }
            else
            {
                if (a == b)
                {
                    return weak_ordering::equivalent;
                }
                if (a < b)
                {
                    return weak_ordering::less;
                }
                return weak_ordering::greater;
            }
        }
    };
    inline constexpr compare_weak_fallback_fn compare_weak_order_fallback = compare_weak_fallback_fn();

    struct compare_partial_fallback_fn
    {
        template <class t, class u>
        [[nodiscard]] constexpr auto operator()(t&& a, u&& b) const -> partial_ordering
        {
            if constexpr (three_way_comparable_with<t, u, partial_ordering>)
            {
                return static_cast<t&&>(a) <=> static_cast<u&&>(b);
            }
            else
            {
                if (a == b)
                {
                    return partial_ordering::equivalent;
                }
                if (a < b)
                {
                    return partial_ordering::less;
                }
                if (b < a)
                {
                    return partial_ordering::greater;
                }
                return partial_ordering::unordered;
            }
        }
    };
    inline constexpr compare_partial_fallback_fn compare_partial_order_fallback = compare_partial_fallback_fn();

    struct synth_three_way_fn
    {
        template <class t, class u>
        [[nodiscard]] constexpr auto operator()(t const& a, u const& b) const
        {
            if constexpr (three_way_comparable_with<t, u>)
            {
                return a <=> b;
            }
            else
            {
                if (a < b)
                {
                    return weak_ordering::less;
                }
                if (b < a)
                {
                    return weak_ordering::greater;
                }
                return weak_ordering::equivalent;
            }
        }
    };
    inline constexpr synth_three_way_fn synth_three_way = synth_three_way_fn();

    template <class t, class u = t>
    using synth_three_way_result = decltype(synth_three_way(declval<t&>(), declval<u&>()));

    template <class t>
    [[nodiscard]] constexpr auto operator==(
        reference_wrapper<t> a,
        reference_wrapper<t> b
    ) -> bool
        requires requires
        {
            {
                a.get() == b.get()
            } -> convertible_to<bool>;
        }
    {
        return a.get() == b.get();
    }

    template <class t, class u>
        requires (!is_same_v<remove_cv_t<t>, remove_cv_t<u>>)
    [[nodiscard]] constexpr auto operator==(
        reference_wrapper<t> a,
        reference_wrapper<u> b
    ) -> bool
        requires requires
        {
            {
                a.get() == b.get()
            } -> convertible_to<bool>;
        }
    {
        return a.get() == b.get();
    }

    template <class t, class u>
        requires (!is_same_v<remove_cvref_t<u>, reference_wrapper<t>>)
    [[nodiscard]] constexpr auto operator==(
        reference_wrapper<t> a,
        u const& b
    ) -> bool
        requires requires
        {
            {
                a.get() == b
            } -> convertible_to<bool>;
        }
    {
        return a.get() == b;
    }

    template <class t>
    [[nodiscard]] constexpr auto operator<=>(
        reference_wrapper<t> a,
        reference_wrapper<t> b
    )
    {
        return synth_three_way(a.get(), b.get());
    }

    template <class t, class u>
        requires (!is_same_v<remove_cv_t<t>, remove_cv_t<u>>)
    [[nodiscard]] constexpr auto operator<=>(
        reference_wrapper<t> a,
        reference_wrapper<u> b
    )
    {
        return synth_three_way(a.get(), b.get());
    }
}

export namespace luna
{
    using std::add_const;
    using std::add_const_t;
    using std::add_cv;
    using std::add_cv_t;
    using std::add_lvalue_reference;
    using std::add_lvalue_reference_t;
    using std::add_pointer;
    using std::add_pointer_t;
    using std::add_rvalue_reference;
    using std::add_rvalue_reference_t;
    using std::add_volatile;
    using std::add_volatile_t;
    using std::aligned_storage;
    using std::aligned_storage_t;
    using std::aligned_union;
    using std::aligned_union_t;
    using std::alignment_of;
    using std::alignment_of_v;
    using std::assignable_from;
    using std::bool_constant;
    using std::common_reference;
    using std::common_reference_t;
    using std::common_reference_with;
    using std::common_type;
    using std::common_type_t;
    using std::common_with;
    using std::compare_three_way;
    using std::conditional;
    using std::conditional_t;
    using std::conjunction;
    using std::conjunction_v;
    using std::constructible_from;
    using std::convertible_to;
    using std::copy_constructible;
    using std::copyable;
    using std::decay;
    using std::decay_t;
    using std::declval;
    using std::default_initializable;
    using std::derived_from;
    using std::destructible;
    using std::disjunction;
    using std::disjunction_v;
    using std::enable_if;
    using std::enable_if_t;
    using std::equality_comparable;
    using std::equality_comparable_with;
    using std::extent;
    using std::extent_v;
    using std::false_type;
    using std::floating_point;
    using std::integral;
    using std::integral_constant;
    using std::invocable;
    using std::invoke_result;
    using std::invoke_result_t;
    using std::is_arithmetic;
    using std::is_arithmetic_v;
    using std::is_array;
    using std::is_array_v;
    using std::is_assignable;
    using std::is_assignable_v;
    using std::is_base_of;
    using std::is_base_of_v;
    using std::is_virtual_base_of;
    using std::is_virtual_base_of_v;
    using std::is_class;
    using std::is_class_v;
    using std::is_compound;
    using std::is_compound_v;
    using std::is_const;
    using std::is_const_v;
    using std::is_constant_evaluated;
    using std::is_constructible;
    using std::is_constructible_v;
    using std::is_convertible;
    using std::is_convertible_v;
    using std::is_copy_assignable;
    using std::is_copy_assignable_v;
    using std::is_copy_constructible;
    using std::is_copy_constructible_v;
    using std::is_default_constructible;
    using std::is_default_constructible_v;
    using std::is_destructible;
    using std::is_destructible_v;
    using std::is_empty;
    using std::is_empty_v;
    using std::is_enum;
    using std::is_enum_v;
    using std::is_floating_point;
    using std::is_floating_point_v;
    using std::is_function;
    using std::is_function_v;
    using std::is_fundamental;
    using std::is_fundamental_v;
    using std::is_integral;
    using std::is_integral_v;
    using std::is_invocable;
    using std::is_invocable_r;
    using std::is_invocable_r_v;
    using std::is_invocable_v;
    using std::is_lvalue_reference;
    using std::is_lvalue_reference_v;
    using std::is_member_pointer;
    using std::is_member_pointer_v;
    using std::is_move_assignable;
    using std::is_move_assignable_v;
    using std::is_move_constructible;
    using std::is_move_constructible_v;
    using std::is_nothrow_constructible;
    using std::is_nothrow_constructible_v;
    using std::is_nothrow_destructible;
    using std::is_nothrow_destructible_v;
    using std::is_nothrow_move_constructible;
    using std::is_nothrow_move_constructible_v;
    using std::is_null_pointer;
    using std::is_null_pointer_v;
    using std::is_object;
    using std::is_object_v;
    using std::is_pointer;
    using std::is_pointer_v;
    using std::is_reference;
    using std::is_reference_v;
    using std::is_rvalue_reference;
    using std::is_rvalue_reference_v;
    using std::is_same;
    using std::is_same_v;
    using std::is_scalar;
    using std::is_scalar_v;
    using std::is_signed;
    using std::is_signed_v;
    using std::is_swappable;
    using std::is_swappable_v;
    using std::is_trivially_copyable;
    using std::is_trivially_copyable_v;
    using std::is_trivially_destructible;
    using std::is_trivially_destructible_v;
    using std::is_union;
    using std::is_union_v;
    using std::is_unsigned;
    using std::is_unsigned_v;
    using std::is_void;
    using std::is_void_v;
    using std::is_volatile;
    using std::is_volatile_v;
    using std::make_signed;
    using std::make_signed_t;
    using std::make_unsigned;
    using std::make_unsigned_t;
    using std::movable;
    using std::move_constructible;
    using std::negation;
    using std::negation_v;
    using std::partial_ordering;
    using std::predicate;
    using std::rank;
    using std::rank_v;
    using std::reference_wrapper;
    using std::regular;
    using std::remove_all_extents;
    using std::remove_all_extents_t;
    using std::remove_const;
    using std::remove_const_t;
    using std::remove_cv;
    using std::remove_cv_t;
    using std::remove_cvref;
    using std::remove_cvref_t;
    using std::remove_extent;
    using std::remove_extent_t;
    using std::remove_pointer;
    using std::remove_pointer_t;
    using std::remove_reference;
    using std::remove_reference_t;
    using std::remove_volatile;
    using std::remove_volatile_t;
    using std::same_as;
    using std::semiregular;
    using std::signed_integral;
    using std::strong_ordering;
    using std::swappable;
    using std::totally_ordered;
    using std::true_type;
    using std::type_identity;
    using std::type_identity_t;
    using std::underlying_type;
    using std::underlying_type_t;
    using std::unsigned_integral;
    using std::void_t;
    using std::weak_ordering;
}
