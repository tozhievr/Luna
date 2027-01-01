/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.memory;
import std.functional;

export namespace std
{
    template <typename char_t>
    struct char_traits;

    template <typename char_t, typename traits_t>
    class basic_istream;

    template <typename char_t, typename traits_t>
    class basic_ostream;

    template <typename char_t, typename traits_t>
    class basic_streambuf;

    struct input_iterator_tag
    {
    };

    struct output_iterator_tag
    {
    };

    struct forward_iterator_tag : public input_iterator_tag
    {
    };

    struct bidirectional_iterator_tag : public forward_iterator_tag
    {
    };

    struct random_access_iterator_tag : public bidirectional_iterator_tag
    {
    };

    struct contiguous_iterator_tag : public random_access_iterator_tag
    {
    };

    template <typename t>
    struct incrementable_traits
    {
    };

    template <typename t>
        requires is_object_v<t>
    struct incrementable_traits<t*>
    {
        using difference_type = ptrdiff_t;
    };

    template <typename t>
    struct incrementable_traits<t const> : incrementable_traits<t>
    {
    };

    template <typename t>
        requires requires
        {
            typename t::difference_type;
        }
    struct incrementable_traits<t>
    {
        using difference_type = typename t::difference_type;
    };

    template <typename t>
        requires (!requires
        {
            typename t::difference_type;
        })
        && requires(t const& a, t const& b)
        {
            {
                a - b
            } -> integral;
        }
    struct incrementable_traits<t>
    {
        using difference_type = make_signed_t<decltype(declval<t>() - declval<t>())>;
    };

    template <typename t>
    struct iterator_traits;

    namespace detail
    {
        template <typename t>
        inline constexpr bool is_primary_iter_traits = false;

        template <typename t>
        struct has_iter_types_helper
        {
            static constexpr bool value = requires
            {
                typename t::difference_type;
                typename t::value_type;
                typename t::reference;
                typename t::iterator_category;
            };
        };

        template <typename t>
        struct cond_value_type
        {
        };

        template <typename t>
            requires is_object_v<t>
        struct cond_value_type<t>
        {
            using value_type = remove_cv_t<t>;
        };
    }

    template <typename t>
    struct indirectly_readable_traits
    {
    };

    template <typename t>
    struct indirectly_readable_traits<t*> : detail::cond_value_type<t>
    {
    };

    template <typename t>
        requires is_array_v<t>
    struct indirectly_readable_traits<t>
    {
        using value_type = remove_cv_t<remove_extent_t<t>>;
    };

    template <typename t>
    struct indirectly_readable_traits<t const> : indirectly_readable_traits<t>
    {
    };

    template <typename t>
        requires requires
        {
            typename t::value_type;
        }
    struct indirectly_readable_traits<t> : detail::cond_value_type<typename t::value_type>
    {
    };

    template <typename t>
        requires requires
        {
            typename t::element_type;
        }
    struct indirectly_readable_traits<t> : detail::cond_value_type<typename t::element_type>
    {
    };

    template <typename t>
        requires requires
        {
            typename t::value_type;
            typename t::element_type;
        }
    struct indirectly_readable_traits<t>
    {
    };

    template <typename t>
        requires requires
        {
            typename t::value_type;
            typename t::element_type;
        }
        && same_as<remove_cv_t<typename t::value_type>, remove_cv_t<typename t::element_type>>
    struct indirectly_readable_traits<t> : detail::cond_value_type<typename t::value_type>
    {
    };

    namespace detail
    {
        template <typename it>
        struct iter_traits_helper
        {
            using type = iterator_traits<it>;
        };

        template <typename it>
            requires is_primary_iter_traits<iterator_traits<it>>
        struct iter_traits_helper<it>
        {
            using type = it;
        };

        template <typename it>
        struct iter_pointer_or_void
        {
            using type = void;
        };

        template <typename it>
            requires requires
            {
                typename it::pointer;
            }
        struct iter_pointer_or_void<it>
        {
            using type = typename it::pointer;
        };

        template <typename it>
        struct cpp17_iter_category
        {
            using type = input_iterator_tag;
        };

        template <typename it>
            requires requires
            {
                typename it::iterator_category;
            }
        struct cpp17_iter_category<it>
        {
            using type = typename it::iterator_category;
        };

        template <typename it>
        inline constexpr bool has_cpp17_input_ops = requires(it i)
        {
            *i;
            {
                ++i
            } -> same_as<it&>;
            {
                i++
            } -> same_as<it>;
        };

        template <typename it>
        struct iterator_traits_impl
        {
        };

        template <typename it>
            requires has_iter_types_helper<it>::value
        struct iterator_traits_impl<it>
        {
            using iterator_category = typename it::iterator_category;
            using value_type = typename it::value_type;
            using difference_type = typename it::difference_type;
            using pointer = typename iter_pointer_or_void<it>::type;
            using reference = typename it::reference;
        };

        template <typename it>
            requires (!has_iter_types_helper<it>::value)
            && requires(it& i)
            {
                *i;
                ++i;
            }
            && (!requires
            {
                typename it::value_type;
            })
        struct iterator_traits_impl<it>
        {
            using iterator_category = output_iterator_tag;
            using value_type = void;
            using difference_type = void;
            using pointer = void;
            using reference = void;
        };
    }

    template <typename it>
    struct iterator_traits : detail::iterator_traits_impl<it>
    {
    };

    template <typename t>
        requires is_object_v<t>
    struct iterator_traits<t*>
    {
        using iterator_concept = contiguous_iterator_tag;
        using iterator_category = random_access_iterator_tag;
        using value_type = remove_cv_t<t>;
        using difference_type = ptrdiff_t;
        using pointer = t*;
        using reference = t&;
    };

    template <typename t>
    using iter_difference_t = typename detail::iter_traits_helper<remove_cvref_t<t>>::type::difference_type;

    template <typename t>
    using iter_value_t = typename indirectly_readable_traits<remove_cvref_t<t>>::value_type;

    template <typename t>
        requires requires
        {
            typename iterator_traits<remove_cvref_t<t>>::value_type;
        }
        && (!requires
        {
            typename indirectly_readable_traits<remove_cvref_t<t>>::value_type;
        })
    using iter_value_fallback_t = typename iterator_traits<remove_cvref_t<t>>::value_type;

    namespace detail
    {
        template <typename t>
        concept can_deref = requires(t& i)
        {
            *i;
        };
    }

    template <detail::can_deref t>
    using iter_reference_t = decltype(*declval<t&>());

    namespace ranges
    {
        namespace detail_iter_move
        {
            void iter_move();

            template <typename t>
            concept has_adl_iter_move = (is_class_v<remove_cvref_t<t>> || is_enum_v<remove_cvref_t<t>>)
                && requires(t&& x)
                {
                    iter_move(static_cast<t&&>(x));
                };

            struct iter_move_fn
            {
                template <typename t>
                    requires has_adl_iter_move<t>
                constexpr decltype(auto) operator()(t&& x) const
                    noexcept(noexcept(iter_move(static_cast<t&&>(x))))
                {
                    return iter_move(static_cast<t&&>(x));
                }

                template <typename t>
                    requires (!has_adl_iter_move<t>)
                    && requires(t&& x)
                    {
                        *static_cast<t&&>(x);
                    }
                constexpr decltype(auto) operator()(t&& x) const
                    noexcept(noexcept(*static_cast<t&&>(x)))
                {
                    if constexpr (is_lvalue_reference_v<decltype(*static_cast<t&&>(x))>)
                    {
                        return std::move(*static_cast<t&&>(x));
                    }
                    else
                    {
                        return *static_cast<t&&>(x);
                    }
                }
            };
        }

        inline constexpr detail_iter_move::iter_move_fn iter_move = detail_iter_move::iter_move_fn();
    }

    template <detail::can_deref t>
        requires requires(t& i)
        {
            ranges::iter_move(i);
        }
    using iter_rvalue_reference_t = decltype(ranges::iter_move(declval<t&>()));

    template <typename t>
    using iter_const_reference_t = common_reference_t<iter_value_t<t> const&&, iter_reference_t<t>>;

    namespace detail
    {
        template <typename t>
        concept indirectly_readable_impl =
            requires(t const it)
            {
                typename iter_value_t<t>;
                typename iter_reference_t<t>;
                typename iter_rvalue_reference_t<t>;
                {
                    *it
                } -> same_as<iter_reference_t<t>>;
                {
                    ranges::iter_move(it)
                } -> same_as<iter_rvalue_reference_t<t>>;
            }
            && common_reference_with<iter_reference_t<t>&&, iter_value_t<t>&>
            && common_reference_with<iter_reference_t<t>&&, iter_rvalue_reference_t<t>&&>
            && common_reference_with<iter_rvalue_reference_t<t>&&, iter_value_t<t> const&>;
    }

    template <typename t>
    concept indirectly_readable = detail::indirectly_readable_impl<remove_cvref_t<t>>;

    template <indirectly_readable t>
    using iter_common_reference_t = common_reference_t<iter_reference_t<t>, iter_value_t<t>&>;

    template <typename out, typename t>
    concept indirectly_writable = requires(out&& o, t&& v)
    {
        *o = forward<t>(v);
        *forward<out>(o) = forward<t>(v);
        const_cast<iter_reference_t<out> const&&>(*o) = forward<t>(v);
        const_cast<iter_reference_t<out> const&&>(*forward<out>(o)) = forward<t>(v);
    };

    namespace detail
    {
        template <typename t>
        concept is_signed_integer_like = signed_integral<t>;

        template <typename t>
        concept is_integer_like = integral<t>;
    }

    template <typename i>
    concept weakly_incrementable = movable<i>
        && requires(i it)
        {
            typename iter_difference_t<i>;
            requires detail::is_signed_integer_like<iter_difference_t<i>>;
            {
                ++it
            } -> same_as<i&>;
            it++;
        };

    template <typename i>
    concept incrementable = regular<i>
        && weakly_incrementable<i>
        && requires(i it)
        {
            {
                it++
            } -> same_as<i>;
        };

    template <typename i>
    concept input_or_output_iterator = requires(i it)
    {
        {
            *it
        };
    } && weakly_incrementable<i>;

    template <typename s, typename i>
    concept sentinel_for = semiregular<s>
        && input_or_output_iterator<i>
        && requires(s const& sent, i const& it)
        {
            {
                it == sent
            } -> convertible_to<bool>;
            {
                it != sent
            } -> convertible_to<bool>;
            {
                sent == it
            } -> convertible_to<bool>;
            {
                sent != it
            } -> convertible_to<bool>;
        };

    template <typename s, typename i>
    inline constexpr bool disable_sized_sentinel_for = false;

    template <typename s, typename i>
    concept sized_sentinel_for = sentinel_for<s, i>
        && !disable_sized_sentinel_for<remove_cv_t<s>, remove_cv_t<i>>
        && requires(i const& it, s const& sent)
        {
            {
                sent - it
            } -> same_as<iter_difference_t<i>>;
            {
                it - sent
            } -> same_as<iter_difference_t<i>>;
        };

    namespace detail
    {
        template <typename i>
        struct iter_concept_impl
        {
            using type = typename iterator_traits<i>::iterator_category;
        };

        template <typename i>
            requires requires
            {
                typename iterator_traits<i>::iterator_concept;
            }
        struct iter_concept_impl<i>
        {
            using type = typename iterator_traits<i>::iterator_concept;
        };

        template <typename i>
            requires (!requires
            {
                typename iterator_traits<i>::iterator_concept;
            })
            && requires
            {
                typename i::iterator_concept;
            }
        struct iter_concept_impl<i>
        {
            using type = typename i::iterator_concept;
        };

        template <typename i>
        using iter_concept = typename iter_concept_impl<remove_cvref_t<i>>::type;
    }

    template <typename i>
    concept input_iterator = input_or_output_iterator<i>
        && indirectly_readable<i>
        && requires
        {
            typename detail::iter_concept<i>;
        }
        && derived_from<detail::iter_concept<i>, input_iterator_tag>;

    template <typename i, typename t>
    concept output_iterator = input_or_output_iterator<i>
        && indirectly_writable<i, t>
        && requires(i it, t&& val)
        {
            *it++ = forward<t>(val);
        };

    template <typename i>
    concept forward_iterator = input_iterator<i>
        && derived_from<detail::iter_concept<i>, forward_iterator_tag>
        && incrementable<i>
        && sentinel_for<i, i>;

    template <typename i>
    concept bidirectional_iterator = forward_iterator<i>
        && derived_from<detail::iter_concept<i>, bidirectional_iterator_tag>
        && requires(i it)
        {
            {
                --it
            } -> same_as<i&>;
            {
                it--
            } -> same_as<i>;
        };

    template <typename i>
    concept random_access_iterator = bidirectional_iterator<i>
        && derived_from<detail::iter_concept<i>, random_access_iterator_tag>
        && totally_ordered<i>
        && sized_sentinel_for<i, i>
        && requires(i it, i const cit, iter_difference_t<i> const n)
        {
            {
                it += n
            } -> same_as<i&>;
            {
                cit + n
            } -> same_as<i>;
            {
                n + cit
            } -> same_as<i>;
            {
                it -= n
            } -> same_as<i&>;
            {
                cit - n
            } -> same_as<i>;
            {
                cit[n]
            } -> same_as<iter_reference_t<i>>;
        };

    template <typename i>
    concept contiguous_iterator = random_access_iterator<i>
        && derived_from<detail::iter_concept<i>, contiguous_iterator_tag>
        && is_lvalue_reference_v<iter_reference_t<i>>
        && same_as<iter_value_t<i>, remove_cvref_t<iter_reference_t<i>>>
        && requires(i const& it)
        {
            {
                to_address(it)
            } -> same_as<add_pointer_t<iter_reference_t<i>>>;
        };

    template <typename in, typename out>
    concept indirectly_movable = indirectly_readable<in>
        && indirectly_writable<out, iter_rvalue_reference_t<in>>;

    template <typename in, typename out>
    concept indirectly_movable_storable = indirectly_movable<in, out>
        && indirectly_writable<out, iter_value_t<in>>
        && movable<iter_value_t<in>>
        && constructible_from<iter_value_t<in>, iter_rvalue_reference_t<in>>
        && assignable_from<iter_value_t<in>&, iter_rvalue_reference_t<in>>;

    template <typename in, typename out>
    concept indirectly_copyable = indirectly_readable<in>
        && indirectly_writable<out, iter_reference_t<in>>;

    template <typename in, typename out>
    concept indirectly_copyable_storable = indirectly_copyable<in, out>
        && indirectly_writable<out, iter_value_t<in>&>
        && indirectly_writable<out, iter_value_t<in> const&>
        && indirectly_writable<out, iter_value_t<in>&&>
        && indirectly_writable<out, iter_value_t<in> const&&>
        && copyable<iter_value_t<in>>
        && constructible_from<iter_value_t<in>, iter_reference_t<in>>
        && assignable_from<iter_value_t<in>&, iter_reference_t<in>>;

    namespace ranges
    {
        namespace detail_iter_swap
        {
            void iter_swap();

            template <typename x, typename y>
            concept has_adl_iter_swap = (is_class_v<remove_cvref_t<x>> || is_enum_v<remove_cvref_t<x>>
                || is_class_v<remove_cvref_t<y>> || is_enum_v<remove_cvref_t<y>>)
                && requires(x&& a, y&& b)
                {
                    iter_swap(static_cast<x&&>(a), static_cast<y&&>(b));
                };

            struct iter_swap_fn
            {
                // Arithmetic values reached through raw pointers have no ADL
                // customization, proxy reference or throwing move operation.
                template <typename t>
                    requires is_arithmetic_v<t> && (!is_const_v<t>)
                constexpr void operator()(t* a, t* b) const noexcept
                {
                    t saved = *a;
                    *a = *b;
                    *b = saved;
                }

                template <typename x, typename y>
                    requires has_adl_iter_swap<x, y>
                constexpr void operator()(x&& a, y&& b) const
                    noexcept(noexcept(iter_swap(static_cast<x&&>(a), static_cast<y&&>(b))))
                {
                    (void)iter_swap(static_cast<x&&>(a), static_cast<y&&>(b));
                }

                template <typename x, typename y>
                    requires (!has_adl_iter_swap<x, y>)
                    && indirectly_readable<x>
                    && indirectly_readable<y>
                    && swappable_with<iter_reference_t<x>, iter_reference_t<y>>
                constexpr void operator()(x&& a, y&& b) const
                    noexcept(noexcept(swap(*static_cast<x&&>(a), *static_cast<y&&>(b))))
                {
                    swap(*static_cast<x&&>(a), *static_cast<y&&>(b));
                }

                template <typename x, typename y>
                    requires (!has_adl_iter_swap<x, y>)
                    && (!swappable_with<iter_reference_t<x>, iter_reference_t<y>>)
                    && indirectly_movable_storable<x, y>
                    && indirectly_movable_storable<y, x>
                constexpr void operator()(x&& a, y&& b) const
                {
                    iter_value_t<x> tmp(iter_move(a));
                    *a = iter_move(b);
                    *b = std::move(tmp);
                }
            };
        }

        inline constexpr detail_iter_swap::iter_swap_fn iter_swap = detail_iter_swap::iter_swap_fn();
    }

    template <typename f, typename i>
    concept indirectly_unary_invocable = indirectly_readable<i>
        && copy_constructible<f>
        && invocable<f&, iter_value_t<i>&>
        && invocable<f&, iter_reference_t<i>>
        && invocable<f&, iter_common_reference_t<i>>
        && common_reference_with<
            invoke_result_t<f&, iter_value_t<i>&>,
            invoke_result_t<f&, iter_reference_t<i>>
        >;

    template <typename f, typename i>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    concept indirectly_regular_unary_invocable = indirectly_readable<i>
        && copy_constructible<f>
        && regular_invocable<f&, iter_value_t<i>&>
        && regular_invocable<f&, iter_reference_t<i>>
        && regular_invocable<f&, iter_common_reference_t<i>>
        && common_reference_with<
            invoke_result_t<f&, iter_value_t<i>&>,
            invoke_result_t<f&, iter_reference_t<i>>
        >;

    template <typename f, typename i>
    concept indirect_unary_predicate = indirectly_readable<i>
        && copy_constructible<f>
        && predicate<f&, iter_value_t<i>&>
        && predicate<f&, iter_reference_t<i>>
        && predicate<f&, iter_common_reference_t<i>>;

    template <typename f, typename i1, typename i2>
    concept indirect_binary_predicate = indirectly_readable<i1>
        && indirectly_readable<i2>
        && copy_constructible<f>
        && predicate<f&, iter_value_t<i1>&, iter_value_t<i2>&>
        && predicate<f&, iter_value_t<i1>&, iter_reference_t<i2>>
        && predicate<f&, iter_reference_t<i1>, iter_value_t<i2>&>
        && predicate<f&, iter_reference_t<i1>, iter_reference_t<i2>>
        && predicate<f&, iter_common_reference_t<i1>, iter_common_reference_t<i2>>;

    template <typename f, typename i1, typename i2 = i1>
    concept indirect_equivalence_relation = indirectly_readable<i1>
        && indirectly_readable<i2>
        && copy_constructible<f>
        && equivalence_relation<f&, iter_value_t<i1>&, iter_value_t<i2>&>
        && equivalence_relation<f&, iter_value_t<i1>&, iter_reference_t<i2>>
        && equivalence_relation<f&, iter_reference_t<i1>, iter_value_t<i2>&>
        && equivalence_relation<f&, iter_reference_t<i1>, iter_reference_t<i2>>
        && equivalence_relation<f&, iter_common_reference_t<i1>, iter_common_reference_t<i2>>;

    template <typename f, typename i1, typename i2 = i1>
    concept indirect_strict_weak_order = indirectly_readable<i1>
        && indirectly_readable<i2>
        && copy_constructible<f>
        && strict_weak_order<f&, iter_value_t<i1>&, iter_value_t<i2>&>
        && strict_weak_order<f&, iter_value_t<i1>&, iter_reference_t<i2>>
        && strict_weak_order<f&, iter_reference_t<i1>, iter_value_t<i2>&>
        && strict_weak_order<f&, iter_reference_t<i1>, iter_reference_t<i2>>
        && strict_weak_order<f&, iter_common_reference_t<i1>, iter_common_reference_t<i2>>;

    template <typename f, typename... is>
        requires (indirectly_readable<is> && ...)
        && invocable<f, iter_reference_t<is>...>
    using indirect_result_t = invoke_result_t<f, iter_reference_t<is>...>;

    template <indirectly_readable i, indirectly_regular_unary_invocable<i> proj>
    struct projected
    {
        using value_type = remove_cvref_t<indirect_result_t<proj&, i>>;
        indirect_result_t<proj&, i> operator*() const;
    };

    template <weakly_incrementable i, typename proj>
    struct incrementable_traits<projected<i, proj>>
    {
        using difference_type = iter_difference_t<i>;
    };

    template <typename i1, typename i2 = i1>
    concept indirectly_swappable = indirectly_readable<i1>
        && indirectly_readable<i2>
        && requires(i1 const i_1, i2 const i_2)
        {
            ranges::iter_swap(i_1, i_1);
            ranges::iter_swap(i_2, i_2);
            ranges::iter_swap(i_1, i_2);
            ranges::iter_swap(i_2, i_1);
        };

    template <typename i1, typename i2, typename r, typename p1 = identity, typename p2 = identity>
    concept indirectly_comparable = indirect_binary_predicate<r, projected<i1, p1>, projected<i2, p2>>;

    template <typename i>
    concept permutable = forward_iterator<i>
        && indirectly_movable_storable<i, i>
        && indirectly_swappable<i, i>;

    template <typename i1, typename i2, typename out, typename r = less<void>,
        typename p1 = identity, typename p2 = identity>
    concept mergeable = input_iterator<i1>
        && input_iterator<i2>
        && weakly_incrementable<out>
        && indirectly_copyable<i1, out>
        && indirectly_copyable<i2, out>
        && indirect_strict_weak_order<r, projected<i1, p1>, projected<i2, p2>>;

    template <typename i, typename r = less<void>, typename p = identity>
    concept sortable = permutable<i>
        && indirect_strict_weak_order<r, projected<i, p>>;

    struct default_sentinel_t
    {
    };

    inline constexpr default_sentinel_t default_sentinel = default_sentinel_t();

    struct unreachable_sentinel_t
    {
        template <weakly_incrementable i>
        friend constexpr auto operator==(unreachable_sentinel_t, i const&) noexcept -> bool
        {
            return false;
        }

        template <weakly_incrementable i>
        friend constexpr auto operator==(i const&, unreachable_sentinel_t) noexcept -> bool
        {
            return false;
        }

        template <weakly_incrementable i>
        friend constexpr auto operator!=(unreachable_sentinel_t, i const&) noexcept -> bool
        {
            return true;
        }

        template <weakly_incrementable i>
        friend constexpr auto operator!=(i const&, unreachable_sentinel_t) noexcept -> bool
        {
            return true;
        }
    };

    inline constexpr unreachable_sentinel_t unreachable_sentinel = unreachable_sentinel_t();

    template <typename iter>
    class reverse_iterator
    {
      public:

        using iterator_type = iter;
        using iterator_concept = conditional_t<
            random_access_iterator<iter>,
            random_access_iterator_tag,
            bidirectional_iterator_tag
        >;
        using iterator_category = conditional_t<
            derived_from<typename iterator_traits<iter>::iterator_category, random_access_iterator_tag>,
            random_access_iterator_tag,
            typename iterator_traits<iter>::iterator_category
        >;
        using value_type = iter_value_t<iter>;
        using difference_type = iter_difference_t<iter>;
        using pointer = typename iterator_traits<iter>::pointer;
        using reference = iter_reference_t<iter>;

        constexpr reverse_iterator() = default;

        constexpr explicit reverse_iterator(iter x)
            : current(std::move(x))
        {
        }

        template <typename u>
            requires (!is_same_v<u, iter>) && convertible_to<u const&, iter>
        constexpr reverse_iterator(reverse_iterator<u> const& other)
            : current(other.base())
        {
        }

        template <typename u>
            requires (!is_same_v<u, iter>)
            && convertible_to<u const&, iter>
            && assignable_from<iter&, u const&>
        constexpr auto operator=(reverse_iterator<u> const& other) -> reverse_iterator&
        {
            current = other.base();
            return *this;
        }

        [[nodiscard]] constexpr auto base() const -> iter
        {
            return current;
        }

        [[nodiscard]] constexpr auto operator*() const -> reference
        {
            iter tmp = current;
            --tmp;
            return *tmp;
        }

        [[nodiscard]] constexpr auto operator->() const -> pointer
            requires is_pointer_v<iter>
            || requires(iter const i)
            {
                i.operator->();
            }
        {
            if constexpr (is_pointer_v<iter>)
            {
                return current - 1;
            }
            else
            {
                iter tmp = current;
                --tmp;
                return tmp.operator->();
            }
        }

        constexpr auto operator++() -> reverse_iterator&
        {
            --current;
            return *this;
        }

        constexpr auto operator++(int) -> reverse_iterator
        {
            reverse_iterator tmp = *this;
            --current;
            return tmp;
        }

        constexpr auto operator--() -> reverse_iterator&
        {
            ++current;
            return *this;
        }

        constexpr auto operator--(int) -> reverse_iterator
        {
            reverse_iterator tmp = *this;
            ++current;
            return tmp;
        }

        [[nodiscard]] constexpr auto operator+(difference_type n) const -> reverse_iterator
        {
            return reverse_iterator(current - n);
        }

        constexpr auto operator+=(difference_type n) -> reverse_iterator&
        {
            current -= n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator-(difference_type n) const -> reverse_iterator
        {
            return reverse_iterator(current + n);
        }

        constexpr auto operator-=(difference_type n) -> reverse_iterator&
        {
            current += n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator[](difference_type n) const -> decltype(auto)
        {
            return *(*this + n);
        }

        friend constexpr auto iter_move(reverse_iterator const& i)
            -> iter_rvalue_reference_t<iter>
        {
            iter tmp = i.base();
            --tmp;
            return ranges::iter_move(tmp);
        }

        template <indirectly_swappable<iter> iter2>
        friend constexpr void iter_swap(
            reverse_iterator const& x,
            reverse_iterator<iter2> const& y
        )
        {
            iter tmp_x = x.base();
            --tmp_x;
            iter2 tmp_y = y.base();
            --tmp_y;
            ranges::iter_swap(tmp_x, tmp_y);
        }

      protected:

        iter current = iter();

      private:

        static constexpr auto prev_ptr(iter p) noexcept -> iter
        {
            return --p;
        }
    };

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator==(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() == y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator!=(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return !(x == y);
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator<(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() > y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator>(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() < y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator<=(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() >= y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator>=(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() <= y.base();
    }

    template <typename iter1, three_way_comparable_with<iter1> iter2>
    [[nodiscard]] constexpr auto operator<=>(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    )
    {
        return y.base() <=> x.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator-(
        reverse_iterator<iter1> const& x,
        reverse_iterator<iter2> const& y
    ) -> decltype(y.base() - x.base())
    {
        return y.base() - x.base();
    }

    template <typename iter>
    [[nodiscard]] constexpr auto operator+(
        typename reverse_iterator<iter>::difference_type n,
        reverse_iterator<iter> const& x
    ) -> reverse_iterator<iter>
    {
        return x + n;
    }

    template <typename iter>
    [[nodiscard]] constexpr auto make_reverse_iterator(iter i) -> reverse_iterator<iter>
    {
        return reverse_iterator<iter>(std::move(i));
    }

    template <semiregular s>
    class move_sentinel
    {
      public:

        constexpr move_sentinel() = default;

        constexpr explicit move_sentinel(s x)
            : last_(std::move(x))
        {
        }

        template <typename s2>
            requires convertible_to<s2 const&, s>
        constexpr move_sentinel(move_sentinel<s2> const& other)
            : last_(other.base())
        {
        }

        template <typename s2>
            requires assignable_from<s&, s2 const&>
        constexpr auto operator=(move_sentinel<s2> const& other) -> move_sentinel&
        {
            last_ = other.base();
            return *this;
        }

        [[nodiscard]] constexpr auto base() const -> s
        {
            return last_;
        }

      private:

        s last_ = s();
    };

    template <typename iter>
    class move_iterator
    {
      public:

        using iterator_type = iter;
        using iterator_concept = conditional_t<
            random_access_iterator<iter>,
            random_access_iterator_tag,
            conditional_t<
                bidirectional_iterator<iter>,
                bidirectional_iterator_tag,
                conditional_t<
                    forward_iterator<iter>,
                    forward_iterator_tag,
                    input_iterator_tag
                >
            >
        >;
        using iterator_category = conditional_t<
            derived_from<typename iterator_traits<iter>::iterator_category, random_access_iterator_tag>,
            random_access_iterator_tag,
            typename iterator_traits<iter>::iterator_category
        >;
        using value_type = iter_value_t<iter>;
        using difference_type = iter_difference_t<iter>;
        using pointer = iter;
        using reference = iter_rvalue_reference_t<iter>;

        constexpr move_iterator() = default;

        constexpr explicit move_iterator(iter i)
            : current_(std::move(i))
        {
        }

        template <typename u>
            requires (!is_same_v<u, iter>) && convertible_to<u const&, iter>
        constexpr move_iterator(move_iterator<u> const& other)
            : current_(other.base())
        {
        }

        template <typename u>
            requires (!is_same_v<u, iter>)
            && convertible_to<u const&, iter>
            && assignable_from<iter&, u const&>
        constexpr auto operator=(move_iterator<u> const& other) -> move_iterator&
        {
            current_ = other.base();
            return *this;
        }

        [[nodiscard]] constexpr auto base() const& -> iter const&
        {
            return current_;
        }

        constexpr auto base() && -> iter
        {
            return std::move(current_);
        }

        [[nodiscard]] constexpr auto operator*() const -> reference
        {
            return ranges::iter_move(current_);
        }

        [[nodiscard]] constexpr auto operator->() const -> pointer
        {
            return current_;
        }

        constexpr auto operator++() -> move_iterator&
        {
            ++current_;
            return *this;
        }

        constexpr auto operator++(int) -> move_iterator
        {
            move_iterator tmp = *this;
            ++current_;
            return tmp;
        }

        constexpr auto operator--() -> move_iterator&
        {
            --current_;
            return *this;
        }

        constexpr auto operator--(int) -> move_iterator
        {
            move_iterator tmp = *this;
            --current_;
            return tmp;
        }

        [[nodiscard]] constexpr auto operator+(difference_type n) const -> move_iterator
        {
            return move_iterator(current_ + n);
        }

        constexpr auto operator+=(difference_type n) -> move_iterator&
        {
            current_ += n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator-(difference_type n) const -> move_iterator
        {
            return move_iterator(current_ - n);
        }

        constexpr auto operator-=(difference_type n) -> move_iterator&
        {
            current_ -= n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator[](difference_type n) const -> reference
        {
            return ranges::iter_move(current_ + n);
        }

        template <sentinel_for<iter> s>
        friend constexpr auto operator==(
            move_iterator const& x,
            move_sentinel<s> const& y
        ) -> bool
        {
            return x.base() == y.base();
        }

        template <sized_sentinel_for<iter> s>
        friend constexpr auto operator-(
            move_sentinel<s> const& x,
            move_iterator const& y
        ) -> difference_type
        {
            return x.base() - y.base();
        }

        template <sized_sentinel_for<iter> s>
        friend constexpr auto operator-(
            move_iterator const& x,
            move_sentinel<s> const& y
        ) -> difference_type
        {
            return x.base() - y.base();
        }

        friend constexpr auto iter_move(move_iterator const& i)
            -> iter_rvalue_reference_t<iter>
        {
            return ranges::iter_move(i.current_);
        }

        template <indirectly_swappable<iter> iter2>
        friend constexpr void iter_swap(
            move_iterator const& x,
            move_iterator<iter2> const& y
        )
        {
            ranges::iter_swap(x.current_, y.current_);
        }

      private:

        iter current_ = iter();
    };

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator==(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() == y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator<(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> bool
    {
        return x.base() < y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator>(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> bool
    {
        return y < x;
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator<=(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> bool
    {
        return !(y < x);
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator>=(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> bool
    {
        return !(x < y);
    }

    template <typename iter1, three_way_comparable_with<iter1> iter2>
    [[nodiscard]] constexpr auto operator<=>(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    )
    {
        return x.base() <=> y.base();
    }

    template <typename iter1, typename iter2>
    [[nodiscard]] constexpr auto operator-(
        move_iterator<iter1> const& x,
        move_iterator<iter2> const& y
    ) -> decltype(x.base() - y.base())
    {
        return x.base() - y.base();
    }

    template <typename iter>
    [[nodiscard]] constexpr auto operator+(
        typename move_iterator<iter>::difference_type n,
        move_iterator<iter> const& x
    ) -> move_iterator<iter>
    {
        return x + n;
    }

    template <typename iter>
    [[nodiscard]] constexpr auto make_move_iterator(iter i) -> move_iterator<iter>
    {
        return move_iterator<iter>(std::move(i));
    }

    template <input_or_output_iterator iter>
    class counted_iterator
    {
      public:

        using iterator_type = iter;
        using value_type = iter_value_t<iter>;
        using difference_type = iter_difference_t<iter>;
        using iterator_concept = conditional_t<
            contiguous_iterator<iter>,
            contiguous_iterator_tag,
            conditional_t<
                random_access_iterator<iter>,
                random_access_iterator_tag,
                conditional_t<
                    bidirectional_iterator<iter>,
                    bidirectional_iterator_tag,
                    conditional_t<
                        forward_iterator<iter>,
                        forward_iterator_tag,
                        input_iterator_tag
                    >
                >
            >
        >;
        using iterator_category = conditional_t<
            random_access_iterator<iter>,
            random_access_iterator_tag,
            conditional_t<
                bidirectional_iterator<iter>,
                bidirectional_iterator_tag,
                conditional_t<
                    forward_iterator<iter>,
                    forward_iterator_tag,
                    input_iterator_tag
                >
            >
        >;

        constexpr counted_iterator() = default;

        constexpr counted_iterator(iter i, difference_type n)
            : current_(std::move(i))
            , length_(n)
        {
        }

        template <typename iter2>
            requires convertible_to<iter2 const&, iter>
        constexpr counted_iterator(counted_iterator<iter2> const& x)
            : current_(x.base())
            , length_(x.count())
        {
        }

        template <typename iter2>
            requires assignable_from<iter&, iter2 const&>
        constexpr auto operator=(counted_iterator<iter2> const& x) -> counted_iterator&
        {
            current_ = x.base();
            length_ = x.count();
            return *this;
        }

        [[nodiscard]] constexpr auto base() const& -> iter const&
        {
            return current_;
        }

        constexpr auto base() && -> iter
        {
            return std::move(current_);
        }

        [[nodiscard]] constexpr auto count() const noexcept -> difference_type
        {
            return length_;
        }

        [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
        {
            return *current_;
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> auto
            requires contiguous_iterator<iter>
        {
            return to_address(current_);
        }

        constexpr auto operator++() -> counted_iterator&
        {
            ++current_;
            --length_;
            return *this;
        }

        constexpr auto operator++(int) -> counted_iterator
        {
            counted_iterator tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr auto operator--() -> counted_iterator&
            requires bidirectional_iterator<iter>
        {
            --current_;
            ++length_;
            return *this;
        }

        constexpr auto operator--(int) -> counted_iterator
            requires bidirectional_iterator<iter>
        {
            counted_iterator tmp = *this;
            --(*this);
            return tmp;
        }

        [[nodiscard]] constexpr auto operator+(difference_type n) const -> counted_iterator
            requires random_access_iterator<iter>
        {
            return counted_iterator(current_ + n, length_ - n);
        }

        friend constexpr auto operator+(
            difference_type n,
            counted_iterator const& x
        ) -> counted_iterator
            requires random_access_iterator<iter>
        {
            return x + n;
        }

        constexpr auto operator+=(difference_type n) -> counted_iterator&
            requires random_access_iterator<iter>
        {
            current_ += n;
            length_ -= n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator-(difference_type n) const -> counted_iterator
            requires random_access_iterator<iter>
        {
            return counted_iterator(current_ - n, length_ + n);
        }

        template <common_with<iter> iter2>
        friend constexpr auto operator-(
            counted_iterator const& x,
            counted_iterator<iter2> const& y
        ) -> difference_type
        {
            return y.length_ - x.length_;
        }

        friend constexpr auto operator-(
            counted_iterator const& x,
            default_sentinel_t
        ) -> difference_type
        {
            return -x.length_;
        }

        friend constexpr auto operator-(
            default_sentinel_t,
            counted_iterator const& y
        ) -> difference_type
        {
            return y.length_;
        }

        constexpr auto operator-=(difference_type n) -> counted_iterator&
            requires random_access_iterator<iter>
        {
            current_ -= n;
            length_ += n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator[](difference_type n) const -> decltype(auto)
            requires random_access_iterator<iter>
        {
            return current_[n];
        }

        template <common_with<iter> iter2>
        friend constexpr auto operator==(
            counted_iterator const& x,
            counted_iterator<iter2> const& y
        ) -> bool
        {
            return x.length_ == y.length_;
        }

        friend constexpr auto operator==(
            counted_iterator const& x,
            default_sentinel_t
        ) -> bool
        {
            return x.length_ == 0;
        }

        template <common_with<iter> iter2>
        friend constexpr auto operator<=>(
            counted_iterator const& x,
            counted_iterator<iter2> const& y
        ) -> strong_ordering
        {
            return y.length_ <=> x.length_;
        }

        friend constexpr auto iter_move(counted_iterator const& i)
            -> iter_rvalue_reference_t<iter>
            requires input_iterator<iter>
        {
            return ranges::iter_move(i.current_);
        }

        template <indirectly_swappable<iter> iter2>
        friend constexpr void iter_swap(
            counted_iterator const& x,
            counted_iterator<iter2> const& y
        )
        {
            ranges::iter_swap(x.current_, y.current_);
        }

      private:

        iter current_ = iter();
        difference_type length_ = 0;
    };

    template <input_or_output_iterator iter, sentinel_for<iter> sent>
        requires (!same_as<iter, sent>) && copyable<iter>
    class common_iterator
    {
      public:

        using value_type = iter_value_t<iter>;
        using difference_type = iter_difference_t<iter>;
        using iterator_concept = conditional_t<
            forward_iterator<iter>,
            forward_iterator_tag,
            input_iterator_tag
        >;
        using iterator_category = conditional_t<
            forward_iterator<iter>,
            forward_iterator_tag,
            input_iterator_tag
        >;

        constexpr common_iterator() = default;

        constexpr common_iterator(iter i)
            : is_iter_(true)
            , it_(std::move(i))
        {
        }

        constexpr common_iterator(sent s)
            : is_iter_(false)
            , sent_(std::move(s))
        {
        }

        [[nodiscard]] constexpr auto operator*() -> decltype(auto)
        {
            return *it_;
        }

        [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
        {
            return *it_;
        }

        constexpr auto operator++() -> common_iterator&
        {
            ++it_;
            return *this;
        }

        constexpr auto operator++(int) -> decltype(auto)
        {
            if constexpr (forward_iterator<iter>)
            {
                common_iterator tmp = *this;
                ++(*this);
                return tmp;
            }
            else
            {
                return it_++;
            }
        }

        template <typename iter2, sentinel_for<iter> sent2>
            requires sentinel_for<sent, iter2>
        friend constexpr auto operator==(
            common_iterator const& x,
            common_iterator<iter2, sent2> const& y
        ) -> bool
        {
            if (x.is_iter_ && y.is_iter_)
            {
                if constexpr (equality_comparable_with<iter, iter2>)
                {
                    return x.it_ == y.it_;
                }
                return true;
            }
            if (!x.is_iter_ && !y.is_iter_)
            {
                return true;
            }
            if (x.is_iter_)
            {
                return x.it_ == y.sent_;
            }
            return y.it_ == x.sent_;
        }

        template <typename iter2, sized_sentinel_for<iter> sent2>
            requires sized_sentinel_for<sent, iter2>
            && sized_sentinel_for<iter2, iter>
        friend constexpr auto operator-(
            common_iterator const& x,
            common_iterator<iter2, sent2> const& y
        ) -> iter_difference_t<iter2>
        {
            if (x.is_iter_ && y.is_iter_)
            {
                return x.it_ - y.it_;
            }
            if (!x.is_iter_ && !y.is_iter_)
            {
                return 0;
            }
            if (x.is_iter_)
            {
                return x.it_ - y.sent_;
            }
            return x.sent_ - y.it_;
        }

        friend constexpr auto iter_move(common_iterator const& i)
            -> iter_rvalue_reference_t<iter>
            requires input_iterator<iter>
        {
            return ranges::iter_move(i.it_);
        }

        template <indirectly_swappable<iter> iter2, sentinel_for<iter2> sent2>
        friend constexpr void iter_swap(
            common_iterator const& x,
            common_iterator<iter2, sent2> const& y
        )
        {
            ranges::iter_swap(x.it_, y.it_);
        }

      private:

        template <input_or_output_iterator, sentinel_for<iter>>
        friend class common_iterator;

        bool is_iter_ = false;
        iter it_ = iter();
        sent sent_ = sent();
    };

    template <input_iterator iter>
    class basic_const_iterator
    {
      public:

        using iterator_concept = conditional_t<
            contiguous_iterator<iter>,
            contiguous_iterator_tag,
            conditional_t<
                random_access_iterator<iter>,
                random_access_iterator_tag,
                conditional_t<
                    bidirectional_iterator<iter>,
                    bidirectional_iterator_tag,
                    conditional_t<
                        forward_iterator<iter>,
                        forward_iterator_tag,
                        input_iterator_tag
                    >
                >
            >
        >;
        using iterator_category = typename iterator_traits<iter>::iterator_category;
        using value_type = iter_value_t<iter>;
        using difference_type = iter_difference_t<iter>;
        using reference = iter_const_reference_t<iter>;

        constexpr basic_const_iterator() = default;

        constexpr basic_const_iterator(iter current)
            : current_(std::move(current))
        {
        }

        template <convertible_to<iter> u>
        constexpr basic_const_iterator(basic_const_iterator<u> current)
            : current_(std::move(current.base()))
        {
        }

        [[nodiscard]] constexpr auto base() const& -> iter const&
        {
            return current_;
        }

        constexpr auto base() && -> iter
        {
            return std::move(current_);
        }

        [[nodiscard]] constexpr auto operator*() const -> reference
        {
            return static_cast<reference>(*current_);
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> value_type const*
            requires contiguous_iterator<iter>
        {
            return to_address(current_);
        }

        constexpr auto operator++() -> basic_const_iterator&
        {
            ++current_;
            return *this;
        }

        constexpr auto operator++(int) -> basic_const_iterator
        {
            basic_const_iterator tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr auto operator--() -> basic_const_iterator&
            requires bidirectional_iterator<iter>
        {
            --current_;
            return *this;
        }

        constexpr auto operator--(int) -> basic_const_iterator
            requires bidirectional_iterator<iter>
        {
            basic_const_iterator tmp = *this;
            --(*this);
            return tmp;
        }

        constexpr auto operator+=(difference_type n) -> basic_const_iterator&
            requires random_access_iterator<iter>
        {
            current_ += n;
            return *this;
        }

        constexpr auto operator-=(difference_type n) -> basic_const_iterator&
            requires random_access_iterator<iter>
        {
            current_ -= n;
            return *this;
        }

        [[nodiscard]] constexpr auto operator[](difference_type n) const -> reference
            requires random_access_iterator<iter>
        {
            return static_cast<reference>(current_[n]);
        }

        template <sentinel_for<iter> s>
        [[nodiscard]] constexpr auto operator==(s const& sent) const -> bool
        {
            return current_ == sent;
        }

        [[nodiscard]] friend constexpr auto operator==(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
        {
            return a.current_ == b.current_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        )
            requires three_way_comparable<iter>
        {
            return a.current_ <=> b.current_;
        }

        [[nodiscard]] friend constexpr auto operator<(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return a.current_ < b.current_;
        }

        [[nodiscard]] friend constexpr auto operator>(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return b.current_ < a.current_;
        }

        [[nodiscard]] friend constexpr auto operator<=(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return !(b.current_ < a.current_);
        }

        [[nodiscard]] friend constexpr auto operator>=(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return !(a.current_ < b.current_);
        }

        [[nodiscard]] friend constexpr auto operator-(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> difference_type
            requires sized_sentinel_for<iter, iter>
        {
            return a.current_ - b.current_;
        }

        [[nodiscard]] friend constexpr auto operator+(
            basic_const_iterator const& i,
            difference_type n
        ) -> basic_const_iterator
            requires random_access_iterator<iter>
        {
            return basic_const_iterator(i.current_ + n);
        }

        [[nodiscard]] friend constexpr auto operator==(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
        {
            return a.current_ == b.current_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        )
            requires three_way_comparable<iter>
        {
            return a.current_ <=> b.current_;
        }

        [[nodiscard]] friend constexpr auto operator<(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return a.current_ < b.current_;
        }

        [[nodiscard]] friend constexpr auto operator>(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return b.current_ < a.current_;
        }

        [[nodiscard]] friend constexpr auto operator<=(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return !(b.current_ < a.current_);
        }

        [[nodiscard]] friend constexpr auto operator>=(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> bool
            requires random_access_iterator<iter>
        {
            return !(a.current_ < b.current_);
        }

        [[nodiscard]] friend constexpr auto operator-(
            basic_const_iterator const& a,
            basic_const_iterator const& b
        ) -> difference_type
            requires sized_sentinel_for<iter, iter>
        {
            return a.current_ - b.current_;
        }

        [[nodiscard]] friend constexpr auto operator+(
            difference_type n,
            basic_const_iterator const& i
        ) -> basic_const_iterator
            requires random_access_iterator<iter>
        {
            return basic_const_iterator(i.current_ + n);
        }

        [[nodiscard]] friend constexpr auto operator-(
            basic_const_iterator const& i,
            difference_type n
        ) -> basic_const_iterator
            requires random_access_iterator<iter>
        {
            return basic_const_iterator(i.current_ - n);
        }

        template <sized_sentinel_for<iter> s>
        [[nodiscard]] friend constexpr auto operator-(
            basic_const_iterator const& i,
            s const& sent
        ) -> difference_type
        {
            return i.current_ - sent;
        }

        template <sized_sentinel_for<iter> s>
        [[nodiscard]] friend constexpr auto operator-(
            s const& sent,
            basic_const_iterator const& i
        ) -> difference_type
        {
            return sent - i.current_;
        }

      private:

        iter current_ = iter();
    };

    template <input_iterator iter>
    using const_iterator = conditional_t<
        same_as<iter_const_reference_t<iter>, iter_reference_t<iter>>,
        iter,
        basic_const_iterator<iter>
    >;

    template <input_iterator iter>
    [[nodiscard]] constexpr auto make_const_iterator(iter it) -> const_iterator<iter>
    {
        return const_iterator<iter>(std::move(it));
    }

    template <semiregular s>
    using const_sentinel = conditional_t<input_iterator<s>, const_iterator<s>, s>;

    template <semiregular s>
    [[nodiscard]] constexpr auto make_const_sentinel(s sent) -> const_sentinel<s>
    {
        return const_sentinel<s>(std::move(sent));
    }

    template <typename container_t>
    class back_insert_iterator
    {
      public:

        using iterator_category = output_iterator_tag;
        using value_type = void;
        using difference_type = ptrdiff_t;
        using pointer = void;
        using reference = void;
        using container_type = container_t;

        constexpr explicit back_insert_iterator(container_t& x) noexcept
            : container(addressof(x))
        {
        }

        constexpr auto operator=(typename container_t::value_type const& value)
            -> back_insert_iterator&
        {
            container->push_back(value);
            return *this;
        }

        constexpr auto operator=(typename container_t::value_type&& value)
            -> back_insert_iterator&
        {
            container->push_back(std::move(value));
            return *this;
        }

        [[nodiscard]] constexpr auto operator*() noexcept -> back_insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++() noexcept -> back_insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++(int) noexcept -> back_insert_iterator
        {
            return *this;
        }

      protected:

        container_t* container = nullptr;
    };

    template <typename container_t>
    [[nodiscard]] constexpr auto back_inserter(
        container_t& x
    ) noexcept -> back_insert_iterator<container_t>
    {
        return back_insert_iterator<container_t>(x);
    }

    template <typename container_t>
    class front_insert_iterator
    {
      public:

        using iterator_category = output_iterator_tag;
        using value_type = void;
        using difference_type = ptrdiff_t;
        using pointer = void;
        using reference = void;
        using container_type = container_t;

        constexpr explicit front_insert_iterator(container_t& x) noexcept
            : container(addressof(x))
        {
        }

        constexpr auto operator=(typename container_t::value_type const& value)
            -> front_insert_iterator&
        {
            container->push_front(value);
            return *this;
        }

        constexpr auto operator=(typename container_t::value_type&& value)
            -> front_insert_iterator&
        {
            container->push_front(std::move(value));
            return *this;
        }

        [[nodiscard]] constexpr auto operator*() noexcept -> front_insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++() noexcept -> front_insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++(int) noexcept -> front_insert_iterator
        {
            return *this;
        }

      protected:

        container_t* container = nullptr;
    };

    template <typename container_t>
    [[nodiscard]] constexpr auto front_inserter(
        container_t& x
    ) noexcept -> front_insert_iterator<container_t>
    {
        return front_insert_iterator<container_t>(x);
    }

    template <typename container_t>
    class insert_iterator
    {
      public:

        using iterator_category = output_iterator_tag;
        using value_type = void;
        using difference_type = ptrdiff_t;
        using pointer = void;
        using reference = void;
        using container_type = container_t;
        using iter_type = typename container_t::iterator;

        constexpr insert_iterator(container_t& x, iter_type i)
            : container(addressof(x))
            , iter(std::move(i))
        {
        }

        constexpr auto operator=(typename container_t::value_type const& value)
            -> insert_iterator&
        {
            iter = container->insert(iter, value);
            ++iter;
            return *this;
        }

        constexpr auto operator=(typename container_t::value_type&& value)
            -> insert_iterator&
        {
            iter = container->insert(iter, std::move(value));
            ++iter;
            return *this;
        }

        [[nodiscard]] constexpr auto operator*() noexcept -> insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++() noexcept -> insert_iterator&
        {
            return *this;
        }

        constexpr auto operator++(int) noexcept -> insert_iterator&
        {
            return *this;
        }

      protected:

        container_t* container = nullptr;
        iter_type iter = iter_type();
    };

    template <typename container_t>
    [[nodiscard]] constexpr auto inserter(
        container_t& x,
        typename container_t::iterator i
    ) -> insert_iterator<container_t>
    {
        return insert_iterator<container_t>(x, std::move(i));
    }

    template <
        typename t,
        typename char_t = char,
        typename traits_t = char_traits<char_t>,
        typename distance_t = ptrdiff_t
    >
    class istream_iterator
    {
      public:

        using iterator_category = input_iterator_tag;
        using value_type = t;
        using difference_type = distance_t;
        using pointer = t const*;
        using reference = t const&;
        using char_type = char_t;
        using traits_type = traits_t;
        using istream_type = basic_istream<char_t, traits_t>;

        constexpr istream_iterator() noexcept = default;

        constexpr istream_iterator(default_sentinel_t) noexcept
        {
        }

        istream_iterator(istream_type& s)
            : stream_(addressof(s))
        {
            read();
        }

        [[nodiscard]] auto operator*() const noexcept -> t const&
        {
            return value_;
        }

        [[nodiscard]] auto operator->() const noexcept -> t const*
        {
            return addressof(value_);
        }

        auto operator++() -> istream_iterator&
        {
            read();
            return *this;
        }

        auto operator++(int) -> istream_iterator
        {
            istream_iterator tmp = *this;
            read();
            return tmp;
        }

        friend auto operator==(
            istream_iterator const& x,
            istream_iterator const& y
        ) noexcept -> bool
        {
            return x.stream_ == y.stream_;
        }

        friend auto operator==(
            istream_iterator const& x,
            default_sentinel_t
        ) noexcept -> bool
        {
            return x.stream_ == nullptr;
        }

      private:

        void read()
        {
            if (stream_ != nullptr)
            {
                if (!(*stream_ >> value_))
                {
                    stream_ = nullptr;
                }
            }
        }

        istream_type* stream_ = nullptr;
        t value_ = t();
    };

    template <typename t, typename char_t = char, typename traits_t = char_traits<char_t>>
    class ostream_iterator
    {
      public:

        using iterator_category = output_iterator_tag;
        using value_type = void;
        using difference_type = ptrdiff_t;
        using pointer = void;
        using reference = void;
        using char_type = char_t;
        using traits_type = traits_t;
        using ostream_type = basic_ostream<char_t, traits_t>;

        constexpr ostream_iterator(ostream_type& s) noexcept
            : stream_(addressof(s))
        {
        }

        constexpr ostream_iterator(ostream_type& s, char_t const* delimiter) noexcept
            : stream_(addressof(s))
            , delim_(delimiter)
        {
        }

        auto operator=(t const& value) -> ostream_iterator&
        {
            *stream_ << value;
            if (delim_ != nullptr)
            {
                *stream_ << delim_;
            }
            return *this;
        }

        [[nodiscard]] auto operator*() noexcept -> ostream_iterator&
        {
            return *this;
        }

        auto operator++() noexcept -> ostream_iterator&
        {
            return *this;
        }

        auto operator++(int) noexcept -> ostream_iterator&
        {
            return *this;
        }

      private:

        ostream_type* stream_ = nullptr;
        char_t const* delim_ = nullptr;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class istreambuf_iterator
    {
      public:

        using iterator_category = input_iterator_tag;
        using value_type = char_t;
        using difference_type = ptrdiff_t;
        using pointer = char_t*;
        using reference = char_t;
        using char_type = char_t;
        using traits_type = traits_t;
        using int_type = typename traits_t::int_type;
        using streambuf_type = basic_streambuf<char_t, traits_t>;
        using istream_type = basic_istream<char_t, traits_t>;

        constexpr istreambuf_iterator() noexcept = default;

        constexpr istreambuf_iterator(default_sentinel_t) noexcept
        {
        }

        istreambuf_iterator(istream_type& s) noexcept
            : sbuf_(s.rdbuf())
        {
        }

        istreambuf_iterator(streambuf_type* s) noexcept
            : sbuf_(s)
        {
        }

        [[nodiscard]] auto operator*() const -> char_t
        {
            return traits_t::to_char_type(sbuf_->sgetc());
        }

        auto operator++() -> istreambuf_iterator&
        {
            sbuf_->sbumpc();
            return *this;
        }

        auto operator++(int) -> istreambuf_iterator
        {
            istreambuf_iterator tmp = *this;
            sbuf_->sbumpc();
            return tmp;
        }

        [[nodiscard]] auto equal(istreambuf_iterator const& b) const -> bool
        {
            bool a_eof = (sbuf_ == nullptr) || traits_t::eq_int_type(sbuf_->sgetc(), traits_t::eof());
            bool b_eof = (b.sbuf_ == nullptr) || traits_t::eq_int_type(b.sbuf_->sgetc(), traits_t::eof());
            return a_eof == b_eof;
        }

        friend auto operator==(
            istreambuf_iterator const& a,
            istreambuf_iterator const& b
        ) -> bool
        {
            return a.equal(b);
        }

        friend auto operator==(
            istreambuf_iterator const& a,
            default_sentinel_t
        ) -> bool
        {
            return (a.sbuf_ == nullptr) || traits_t::eq_int_type(a.sbuf_->sgetc(), traits_t::eof());
        }

      private:

        streambuf_type* sbuf_ = nullptr;
    };

    template <typename char_t, typename traits_t = char_traits<char_t>>
    class ostreambuf_iterator
    {
      public:

        using iterator_category = output_iterator_tag;
        using value_type = void;
        using difference_type = ptrdiff_t;
        using pointer = void;
        using reference = void;
        using char_type = char_t;
        using traits_type = traits_t;
        using streambuf_type = basic_streambuf<char_t, traits_t>;
        using ostream_type = basic_ostream<char_t, traits_t>;

        ostreambuf_iterator(ostream_type& s) noexcept
            : sbuf_(s.rdbuf())
        {
        }

        ostreambuf_iterator(streambuf_type* s) noexcept
            : sbuf_(s)
        {
        }

        auto operator=(char_t c) -> ostreambuf_iterator&
        {
            if (!failed_ && sbuf_ != nullptr)
            {
                if (traits_t::eq_int_type(sbuf_->sputc(c), traits_t::eof()))
                {
                    failed_ = true;
                }
            }
            return *this;
        }

        [[nodiscard]] auto operator*() noexcept -> ostreambuf_iterator&
        {
            return *this;
        }

        auto operator++() noexcept -> ostreambuf_iterator&
        {
            return *this;
        }

        auto operator++(int) noexcept -> ostreambuf_iterator&
        {
            return *this;
        }

        [[nodiscard]] auto failed() const noexcept -> bool
        {
            return failed_;
        }

      private:

        streambuf_type* sbuf_ = nullptr;
        bool failed_ = false;
    };

    template <typename input_it, typename dist>
    constexpr void advance(input_it& it, dist n)
    {
        auto d = static_cast<typename iterator_traits<input_it>::difference_type>(n);
        if constexpr (random_access_iterator<input_it>
            || is_pointer_v<input_it>)
        {
            it += d;
        }
        else
        {
            while (d > 0)
            {
                --d;
                ++it;
            }
            if constexpr (bidirectional_iterator<input_it>)
            {
                while (d < 0)
                {
                    ++d;
                    --it;
                }
            }
        }
    }

    template <typename input_it>
    [[nodiscard]] constexpr auto distance(
        input_it first,
        input_it last
    ) -> typename iterator_traits<input_it>::difference_type
    {
        if constexpr (random_access_iterator<input_it>
            || is_pointer_v<input_it>)
        {
            return last - first;
        }
        else
        {
            typename iterator_traits<input_it>::difference_type result = 0;
            while (first != last)
            {
                ++first;
                ++result;
            }
            return result;
        }
    }

    template <typename input_it>
    [[nodiscard]] constexpr auto next(
        input_it it,
        typename iterator_traits<input_it>::difference_type n = 1
    ) -> input_it
    {
        std::advance(it, n);
        return it;
    }

    template <typename bidir_it>
    [[nodiscard]] constexpr auto prev(
        bidir_it it,
        typename iterator_traits<bidir_it>::difference_type n = 1
    ) -> bidir_it
    {
        std::advance(it, -n);
        return it;
    }

    namespace ranges
    {
        namespace detail_cpo
        {
            void begin();
            void end();

            template <typename t>
            concept has_member_begin = requires(t& r)
            {
                {
                    r.begin()
                } -> input_or_output_iterator;
            };

            template <typename t>
            concept has_adl_begin = !has_member_begin<t>
                && (is_class_v<remove_cvref_t<t>> || is_enum_v<remove_cvref_t<t>>)
                && requires(t& r)
                {
                    {
                        begin(r)
                    } -> input_or_output_iterator;
                };

            struct begin_fn
            {
                template <typename t, size_t n>
                constexpr auto operator()(t (&arr)[n]) const noexcept -> t*
                {
                    return arr;
                }

                template <has_member_begin t>
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.begin()))
                {
                    return r.begin();
                }

                template <has_adl_begin t>
                constexpr auto operator()(t&& r) const noexcept(noexcept(begin(r)))
                {
                    return begin(r);
                }
            };

            template <typename t>
            concept has_member_end = requires(t& r)
            {
                {
                    r.end()
                };
            };

            template <typename t>
            concept has_adl_end = !has_member_end<t>
                && (is_class_v<remove_cvref_t<t>> || is_enum_v<remove_cvref_t<t>>)
                && requires(t& r)
                {
                    {
                        end(r)
                    };
                };

            struct end_fn
            {
                template <typename t, size_t n>
                constexpr auto operator()(t (&arr)[n]) const noexcept -> t*
                {
                    return arr + n;
                }

                template <has_member_end t>
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.end()))
                {
                    return r.end();
                }

                template <has_adl_end t>
                constexpr auto operator()(t&& r) const noexcept(noexcept(end(r)))
                {
                    return end(r);
                }
            };

            struct cbegin_fn
            {
                template <typename t>
                    requires requires(t const& r)
                    {
                        begin_fn()(r);
                    }
                constexpr auto operator()(t const& r) const noexcept(noexcept(begin_fn()(r)))
                {
                    return begin_fn()(r);
                }
            };

            struct cend_fn
            {
                template <typename t>
                    requires requires(t const& r)
                    {
                        end_fn()(r);
                    }
                constexpr auto operator()(t const& r) const noexcept(noexcept(end_fn()(r)))
                {
                    return end_fn()(r);
                }
            };

            struct size_fn
            {
                template <typename t, size_t n>
                constexpr auto operator()(t const (&)[n]) const noexcept -> size_t
                {
                    return n;
                }

                template <typename t>
                    requires requires(t&& r)
                    {
                        r.size();
                    }
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.size()))
                {
                    return r.size();
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.size();
                    })
                    && requires(t&& r)
                    {
                        end_fn()(r) - begin_fn()(r);
                    }
                constexpr auto operator()(t&& r) const
                {
                    return static_cast<size_t>(end_fn()(r) - begin_fn()(r));
                }
            };

            struct ssize_fn
            {
                template <typename t>
                    requires requires(t&& r)
                    {
                        size_fn()(r);
                    }
                constexpr auto operator()(t&& r) const
                {
                    return static_cast<ptrdiff_t>(size_fn()(r));
                }
            };

            struct empty_fn
            {
                template <typename t>
                    requires requires(t&& r)
                    {
                        r.empty();
                    }
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.empty())) -> bool
                {
                    return static_cast<bool>(r.empty());
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.empty();
                    })
                    && requires(t&& r)
                    {
                        size_fn()(r);
                    }
                constexpr auto operator()(t&& r) const -> bool
                {
                    return size_fn()(r) == 0u;
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.empty();
                    })
                    && (!requires(t&& r)
                    {
                        size_fn()(r);
                    })
                    && requires(t&& r)
                    {
                        begin_fn()(r) == end_fn()(r);
                    }
                constexpr auto operator()(t&& r) const -> bool
                {
                    return begin_fn()(r) == end_fn()(r);
                }
            };

            struct data_fn
            {
                template <typename t>
                    requires requires(t&& r)
                    {
                        r.data();
                    }
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.data()))
                {
                    return r.data();
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.data();
                    })
                    && contiguous_iterator<decltype(begin_fn()(declval<t&>()))>
                constexpr auto operator()(t&& r) const noexcept
                {
                    return to_address(begin_fn()(r));
                }
            };

            struct advance_fn
            {
                template <input_or_output_iterator i>
                constexpr void operator()(i& it, iter_difference_t<i> n) const
                {
                    if constexpr (random_access_iterator<i>)
                    {
                        it += n;
                    }
                    else
                    {
                        while (n > 0)
                        {
                            --n;
                            ++it;
                        }
                        if constexpr (bidirectional_iterator<i>)
                        {
                            while (n < 0)
                            {
                                ++n;
                                --it;
                            }
                        }
                    }
                }

                template <input_or_output_iterator i, sentinel_for<i> s>
                constexpr void operator()(i& it, s bound) const
                {
                    if constexpr (assignable_from<i&, s>)
                    {
                        it = std::move(bound);
                    }
                    else if constexpr (sized_sentinel_for<s, i>)
                    {
                        (*this)(it, bound - it);
                    }
                    else
                    {
                        while (it != bound)
                        {
                            ++it;
                        }
                    }
                }

                template <input_or_output_iterator i, sentinel_for<i> s>
                constexpr auto operator()(
                    i& it,
                    iter_difference_t<i> n,
                    s bound
                ) const -> iter_difference_t<i>
                {
                    if constexpr (sized_sentinel_for<s, i>)
                    {
                        iter_difference_t<i> const dist = bound - it;
                        if ((n >= 0 && n >= dist) || (n < 0 && n <= dist))
                        {
                            (*this)(it, bound);
                            return n - dist;
                        }
                        (*this)(it, n);
                        return 0;
                    }
                    else
                    {
                        while (n > 0 && it != bound)
                        {
                            --n;
                            ++it;
                        }
                        if constexpr (bidirectional_iterator<i> && same_as<i, s>)
                        {
                            while (n < 0 && it != bound)
                            {
                                ++n;
                                --it;
                            }
                        }
                        return n;
                    }
                }
            };

            struct distance_fn
            {
                template <input_or_output_iterator i, sentinel_for<i> s>
                constexpr auto operator()(i first, s last) const -> iter_difference_t<i>
                {
                    if constexpr (sized_sentinel_for<s, i>)
                    {
                        return last - first;
                    }
                    else
                    {
                        iter_difference_t<i> n = 0;
                        while (first != last)
                        {
                            ++first;
                            ++n;
                        }
                        return n;
                    }
                }

                template <typename r>
                    requires requires(r&& rng)
                    {
                        begin_fn()(rng);
                        end_fn()(rng);
                    }
                constexpr auto operator()(r&& rng) const
                {
                    if constexpr (requires
                    {
                        size_fn()(rng);
                    })
                    {
                        return static_cast<iter_difference_t<decltype(begin_fn()(rng))>>(size_fn()(rng));
                    }
                    else
                    {
                        return (*this)(begin_fn()(rng), end_fn()(rng));
                    }
                }
            };

            struct next_fn
            {
                template <input_or_output_iterator i>
                constexpr auto operator()(i x) const -> i
                {
                    ++x;
                    return x;
                }

                template <input_or_output_iterator i>
                constexpr auto operator()(i x, iter_difference_t<i> n) const -> i
                {
                    advance_fn()(x, n);
                    return x;
                }

                template <input_or_output_iterator i, sentinel_for<i> s>
                constexpr auto operator()(i x, s bound) const -> i
                {
                    advance_fn()(x, bound);
                    return x;
                }

                template <input_or_output_iterator i, sentinel_for<i> s>
                constexpr auto operator()(i x, iter_difference_t<i> n, s bound) const -> i
                {
                    (void)advance_fn()(x, n, bound);
                    return x;
                }
            };

            struct prev_fn
            {
                template <bidirectional_iterator i>
                constexpr auto operator()(i x) const -> i
                {
                    --x;
                    return x;
                }

                template <bidirectional_iterator i>
                constexpr auto operator()(i x, iter_difference_t<i> n) const -> i
                {
                    advance_fn()(x, -n);
                    return x;
                }

                template <bidirectional_iterator i>
                constexpr auto operator()(i x, iter_difference_t<i> n, i bound) const -> i
                {
                    (void)advance_fn()(x, -n, bound);
                    return x;
                }
            };
        }

        inline constexpr detail_cpo::begin_fn begin = detail_cpo::begin_fn();
        inline constexpr detail_cpo::end_fn end = detail_cpo::end_fn();
        inline constexpr detail_cpo::cbegin_fn cbegin = detail_cpo::cbegin_fn();
        inline constexpr detail_cpo::cend_fn cend = detail_cpo::cend_fn();
        inline constexpr detail_cpo::size_fn size = detail_cpo::size_fn();
        inline constexpr detail_cpo::ssize_fn ssize = detail_cpo::ssize_fn();
        inline constexpr detail_cpo::empty_fn empty = detail_cpo::empty_fn();
        inline constexpr detail_cpo::data_fn data = detail_cpo::data_fn();
        inline constexpr detail_cpo::advance_fn advance = detail_cpo::advance_fn();
        inline constexpr detail_cpo::distance_fn distance = detail_cpo::distance_fn();
        inline constexpr detail_cpo::next_fn next = detail_cpo::next_fn();
        inline constexpr detail_cpo::prev_fn prev = detail_cpo::prev_fn();
    }

    template <typename c>
    constexpr auto begin(c& cont) -> decltype(cont.begin())
    {
        return cont.begin();
    }

    template <typename c>
    constexpr auto begin(c const& cont) -> decltype(cont.begin())
    {
        return cont.begin();
    }

    template <typename t, size_t n>
    constexpr auto begin(t (&arr)[n]) noexcept -> t*
    {
        return arr;
    }

    template <typename c>
    constexpr auto end(c& cont) -> decltype(cont.end())
    {
        return cont.end();
    }

    template <typename c>
    constexpr auto end(c const& cont) -> decltype(cont.end())
    {
        return cont.end();
    }

    template <typename t, size_t n>
    constexpr auto end(t (&arr)[n]) noexcept -> t*
    {
        return arr + n;
    }

    template <typename c>
    constexpr auto cbegin(c const& cont) noexcept(noexcept(std::begin(cont))) -> decltype(std::begin(cont))
    {
        return std::begin(cont);
    }

    template <typename c>
    constexpr auto cend(c const& cont) noexcept(noexcept(std::end(cont))) -> decltype(std::end(cont))
    {
        return std::end(cont);
    }

    template <typename c>
    constexpr auto rbegin(c& cont) -> decltype(cont.rbegin())
    {
        return cont.rbegin();
    }

    template <typename c>
    constexpr auto rbegin(c const& cont) -> decltype(cont.rbegin())
    {
        return cont.rbegin();
    }

    template <typename t, size_t n>
    constexpr auto rbegin(t (&arr)[n]) noexcept -> reverse_iterator<t*>
    {
        return reverse_iterator<t*>(arr + n);
    }

    template <typename t>
    constexpr auto rbegin(initializer_list<t> il) noexcept -> reverse_iterator<t const*>
    {
        return reverse_iterator<t const*>(il.end());
    }

    template <typename c>
    constexpr auto rend(c& cont) -> decltype(cont.rend())
    {
        return cont.rend();
    }

    template <typename c>
    constexpr auto rend(c const& cont) -> decltype(cont.rend())
    {
        return cont.rend();
    }

    template <typename t, size_t n>
    constexpr auto rend(t (&arr)[n]) noexcept -> reverse_iterator<t*>
    {
        return reverse_iterator<t*>(arr);
    }

    template <typename t>
    constexpr auto rend(initializer_list<t> il) noexcept -> reverse_iterator<t const*>
    {
        return reverse_iterator<t const*>(il.begin());
    }

    template <typename c>
    constexpr auto crbegin(c const& cont) -> decltype(std::rbegin(cont))
    {
        return std::rbegin(cont);
    }

    template <typename c>
    constexpr auto crend(c const& cont) -> decltype(std::rend(cont))
    {
        return std::rend(cont);
    }

    template <typename c>
    constexpr auto size(c const& cont) -> decltype(cont.size())
    {
        return cont.size();
    }

    template <typename t, size_t n>
    constexpr auto size(t const (&)[n]) noexcept -> size_t
    {
        return n;
    }

    template <typename c>
    constexpr auto ssize(c const& cont) -> common_type_t<ptrdiff_t, make_signed_t<decltype(cont.size())>>
    {
        using r_t = common_type_t<ptrdiff_t, make_signed_t<decltype(cont.size())>>;
        return static_cast<r_t>(cont.size());
    }

    template <typename t, ptrdiff_t n>
    constexpr auto ssize(t const (&)[n]) noexcept -> ptrdiff_t
    {
        return n;
    }

    template <typename c>
    [[nodiscard]] constexpr auto empty(c const& cont) -> decltype(cont.empty())
    {
        return cont.empty();
    }

    template <typename t, size_t n>
    [[nodiscard]] constexpr auto empty(t const (&)[n]) noexcept -> bool
    {
        return false;
    }

    template <typename e>
    [[nodiscard]] constexpr auto empty(initializer_list<e> il) noexcept -> bool
    {
        return il.size() == 0u;
    }

    template <typename c>
    constexpr auto data(c& cont) -> decltype(cont.data())
    {
        return cont.data();
    }

    template <typename c>
    constexpr auto data(c const& cont) -> decltype(cont.data())
    {
        return cont.data();
    }

    template <typename t, size_t n>
    constexpr auto data(t (&arr)[n]) noexcept -> t*
    {
        return arr;
    }

    template <typename e>
    constexpr auto data(initializer_list<e> il) noexcept -> e const*
    {
        return il.begin();
    }
}
