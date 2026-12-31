/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.iterator;
import std.vectorize;
import std.execution;

export namespace std
{
    template <typename t, size_t n>
    struct array;

    inline constexpr size_t dynamic_extent = static_cast<size_t>(-1);

    namespace detail
    {
        template <typename t>
        inline constexpr bool is_init_list_v = false;

        template <typename t>
        inline constexpr bool is_init_list_v<initializer_list<t>> = true;

        template <typename t, size_t extent_v>
        struct span_storage
        {
            t* data_ = nullptr;

            constexpr span_storage() noexcept = default;

            constexpr span_storage(t* p, size_t) noexcept
                : data_(p)
            {
            }

            [[nodiscard]] constexpr auto ptr() const noexcept -> t*
            {
                return data_;
            }

            [[nodiscard]] static constexpr auto count() noexcept -> size_t
            {
                return extent_v;
            }
        };

        template <typename t>
        struct span_storage<t, dynamic_extent>
        {
            t* data_ = nullptr;
            size_t size_ = 0u;

            constexpr span_storage() noexcept = default;

            constexpr span_storage(t* p, size_t n) noexcept
                : data_(p)
                , size_(n)
            {
            }

            [[nodiscard]] constexpr auto ptr() const noexcept -> t*
            {
                return data_;
            }

            [[nodiscard]] constexpr auto count() const noexcept -> size_t
            {
                return size_;
            }
        };
    }

    namespace ranges
    {
        template <typename t>
        inline constexpr bool enable_borrowed_range = false;

        template <typename t>
        inline constexpr bool enable_borrowed_range<optional<t&>> = true;

        template <typename t>
        inline constexpr bool enable_view = false;

        template <typename t>
        inline constexpr bool enable_view<optional<t>> = true;

        template <typename t>
        inline constexpr bool disable_sized_range = false;

        struct view_base
        {
        };

        template <typename t>
        concept range = requires(t& r)
        {
            ranges::begin(r);
            ranges::end(r);
        };

        template <typename t>
        concept borrowed_range = range<t>
            && (is_lvalue_reference_v<t> || enable_borrowed_range<remove_cvref_t<t>>);

        template <range r>
        using iterator_t = decltype(ranges::begin(declval<r&>()));

        template <range r>
        using sentinel_t = decltype(ranges::end(declval<r&>()));

        template <range r>
        using const_iterator_t = const_iterator<iterator_t<r>>;

        template <range r>
        using const_sentinel_t = const_sentinel<sentinel_t<r>>;

        template <range r>
        using range_difference_t = iter_difference_t<iterator_t<r>>;

        template <range r>
        using range_value_t = iter_value_t<iterator_t<r>>;

        template <range r>
        using range_reference_t = iter_reference_t<iterator_t<r>>;

        template <range r>
        using range_const_reference_t = iter_const_reference_t<iterator_t<r>>;

        template <range r>
        using range_rvalue_reference_t = iter_rvalue_reference_t<iterator_t<r>>;

        template <range r>
        using range_common_reference_t = iter_common_reference_t<iterator_t<r>>;

        template <typename t>
        concept sized_range = range<t>
            && !disable_sized_range<remove_cvref_t<t>>
            && requires(t& r)
            {
                ranges::size(r);
            };

        template <sized_range r>
        using range_size_t = decltype(ranges::size(declval<r&>()));

        namespace detail_hint
        {
            struct reserve_hint_fn
            {
                template <sized_range r>
                constexpr auto operator()(r&& rng) const noexcept(noexcept(ranges::size(rng)))
                {
                    return ranges::size(rng);
                }

                template <typename r>
                    requires (!sized_range<r>) && requires(r&& rng)
                    {
                        rng.reserve_hint();
                    }
                constexpr auto operator()(r&& rng) const noexcept(noexcept(rng.reserve_hint()))
                {
                    return rng.reserve_hint();
                }
            };
        }

        inline constexpr detail_hint::reserve_hint_fn reserve_hint = detail_hint::reserve_hint_fn();

        template <typename t>
        concept approximately_sized_range = range<t> && requires(t& r)
        {
            ranges::reserve_hint(r);
        };

        template <typename t>
        concept input_range = range<t> && input_iterator<iterator_t<t>>;

        template <typename r, typename t>
        concept output_range = range<r> && output_iterator<iterator_t<r>, t>;

        template <typename t>
        concept forward_range = input_range<t> && forward_iterator<iterator_t<t>>;

        template <typename t>
        concept bidirectional_range = forward_range<t> && bidirectional_iterator<iterator_t<t>>;

        template <typename t>
        concept random_access_range = bidirectional_range<t> && random_access_iterator<iterator_t<t>>;

        template <typename t>
        concept contiguous_range = random_access_range<t>
            && contiguous_iterator<iterator_t<t>>
            && requires(t& r)
            {
                {
                    ranges::data(r)
                } -> same_as<add_pointer_t<range_reference_t<t>>>;
            };

        template <typename t>
        concept common_range = range<t> && same_as<iterator_t<t>, sentinel_t<t>>;

        template <typename t>
        concept constant_range = input_range<t>
            && same_as<range_reference_t<t>, range_const_reference_t<t>>;

        namespace detail_view_enable
        {
            template <typename t>
            inline constexpr bool is_derived_from_view_base = derived_from<t, view_base>;
        }

        template <typename t>
        concept view = range<t>
            && movable<t>
            && (enable_view<remove_cvref_t<t>> || detail_view_enable::is_derived_from_view_base<t>);

        template <typename t>
        concept viewable_range = range<t>
            && ((view<remove_cvref_t<t>> && constructible_from<remove_cvref_t<t>, t>)
                || (!view<remove_cvref_t<t>>
                    && (is_lvalue_reference_v<t>
                        || (movable<remove_reference_t<t>> && !is_lvalue_reference_v<t>))));

        struct dangling
        {
            constexpr dangling() noexcept = default;

            template <typename... args>
            constexpr dangling(args&&...) noexcept
            {
            }
        };

        template <range r>
        using borrowed_iterator_t = conditional_t<borrowed_range<r>, iterator_t<r>, dangling>;

        namespace detail_rcpo
        {
            struct rbegin_fn
            {
                template <typename t, size_t n>
                constexpr auto operator()(t (&arr)[n]) const noexcept
                {
                    return reverse_iterator<t*>(arr + n);
                }

                template <typename t>
                    requires requires(t&& r)
                    {
                        r.rbegin();
                    }
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.rbegin()))
                {
                    return r.rbegin();
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.rbegin();
                    })
                    && bidirectional_range<t>
                    && common_range<t>
                constexpr auto operator()(t&& r) const
                {
                    return make_reverse_iterator(ranges::end(r));
                }
            };

            struct rend_fn
            {
                template <typename t, size_t n>
                constexpr auto operator()(t (&arr)[n]) const noexcept
                {
                    return reverse_iterator<t*>(arr);
                }

                template <typename t>
                    requires requires(t&& r)
                    {
                        r.rend();
                    }
                constexpr auto operator()(t&& r) const noexcept(noexcept(r.rend()))
                {
                    return r.rend();
                }

                template <typename t>
                    requires (!requires(t&& r)
                    {
                        r.rend();
                    })
                    && bidirectional_range<t>
                    && common_range<t>
                constexpr auto operator()(t&& r) const
                {
                    return make_reverse_iterator(ranges::begin(r));
                }
            };

            struct crbegin_fn
            {
                template <typename t>
                constexpr auto operator()(t const& r) const
                {
                    return rbegin_fn()(r);
                }
            };

            struct crend_fn
            {
                template <typename t>
                constexpr auto operator()(t const& r) const
                {
                    return rend_fn()(r);
                }
            };

            struct cdata_fn
            {
                template <typename t>
                constexpr auto operator()(t const& r) const
                {
                    return ranges::data(r);
                }
            };
        }

        inline constexpr detail_rcpo::rbegin_fn rbegin = detail_rcpo::rbegin_fn();
        inline constexpr detail_rcpo::rend_fn rend = detail_rcpo::rend_fn();
        inline constexpr detail_rcpo::crbegin_fn crbegin = detail_rcpo::crbegin_fn();
        inline constexpr detail_rcpo::crend_fn crend = detail_rcpo::crend_fn();
        inline constexpr detail_rcpo::cdata_fn cdata = detail_rcpo::cdata_fn();

        template <typename derived>
            requires is_class_v<derived> && same_as<derived, remove_cv_t<derived>>
        class view_interface : public view_base
        {
          private:

            constexpr auto derived_ptr() noexcept -> derived&
            {
                return static_cast<derived&>(*this);
            }

            constexpr auto derived_ptr() const noexcept -> derived const&
            {
                return static_cast<derived const&>(*this);
            }

          public:

            [[nodiscard]] constexpr auto empty() -> bool
                requires forward_range<derived> || sized_range<derived>
            {
                if constexpr (sized_range<derived>)
                {
                    return ranges::size(derived_ptr()) == 0u;
                }
                else
                {
                    return ranges::begin(derived_ptr()) == ranges::end(derived_ptr());
                }
            }

            [[nodiscard]] constexpr auto empty() const -> bool
                requires forward_range<derived const> || sized_range<derived const>
            {
                if constexpr (sized_range<derived const>)
                {
                    return ranges::size(derived_ptr()) == 0u;
                }
                else
                {
                    return ranges::begin(derived_ptr()) == ranges::end(derived_ptr());
                }
            }

            constexpr explicit operator bool()
                requires requires
                {
                    ranges::empty(derived_ptr());
                }
            {
                return !ranges::empty(derived_ptr());
            }

            constexpr explicit operator bool() const
                requires requires
                {
                    ranges::empty(derived_ptr());
                }
            {
                return !ranges::empty(derived_ptr());
            }

            [[nodiscard]] constexpr auto data()
                requires contiguous_iterator<iterator_t<derived>>
            {
                return to_address(ranges::begin(derived_ptr()));
            }

            [[nodiscard]] constexpr auto data() const
                requires range<derived const> && contiguous_iterator<iterator_t<derived const>>
            {
                return to_address(ranges::begin(derived_ptr()));
            }

            [[nodiscard]] constexpr auto size()
                requires forward_range<derived>
                && sized_sentinel_for<sentinel_t<derived>, iterator_t<derived>>
            {
                return static_cast<make_unsigned_t<range_difference_t<derived>>>(
                    ranges::end(derived_ptr()) - ranges::begin(derived_ptr())
                );
            }

            [[nodiscard]] constexpr auto size() const
                requires forward_range<derived const>
                && sized_sentinel_for<sentinel_t<derived const>, iterator_t<derived const>>
            {
                return static_cast<make_unsigned_t<range_difference_t<derived const>>>(
                    ranges::end(derived_ptr()) - ranges::begin(derived_ptr())
                );
            }

            [[nodiscard]] constexpr auto front() -> decltype(auto)
                requires forward_range<derived>
            {
                return *ranges::begin(derived_ptr());
            }

            [[nodiscard]] constexpr auto front() const -> decltype(auto)
                requires forward_range<derived const>
            {
                return *ranges::begin(derived_ptr());
            }

            [[nodiscard]] constexpr auto back() -> decltype(auto)
                requires bidirectional_range<derived> && common_range<derived>
            {
                return *ranges::prev(ranges::end(derived_ptr()));
            }

            [[nodiscard]] constexpr auto back() const -> decltype(auto)
                requires bidirectional_range<derived const> && common_range<derived const>
            {
                return *ranges::prev(ranges::end(derived_ptr()));
            }

            template <random_access_range r = derived>
            [[nodiscard]] constexpr auto operator[](range_difference_t<r> n) -> decltype(auto)
            {
                return ranges::begin(derived_ptr())[n];
            }

            template <random_access_range r = derived const>
            [[nodiscard]] constexpr auto operator[](range_difference_t<r> n) const -> decltype(auto)
            {
                return ranges::begin(derived_ptr())[n];
            }

            template <random_access_range r = derived>
                requires sized_range<r>
            [[nodiscard]] constexpr auto at(range_difference_t<r> n) -> decltype(auto)
            {
                if (n < 0 || static_cast<size_t>(n) >= static_cast<size_t>(ranges::size(derived_ptr())))
                {
                    throw out_of_range("view_interface::at out of range");
                }
                return ranges::begin(derived_ptr())[n];
            }

            template <random_access_range r = derived const>
                requires sized_range<r>
            [[nodiscard]] constexpr auto at(range_difference_t<r> n) const -> decltype(auto)
            {
                if (n < 0 || static_cast<size_t>(n) >= static_cast<size_t>(ranges::size(derived_ptr())))
                {
                    throw out_of_range("view_interface::at out of range");
                }
                return ranges::begin(derived_ptr())[n];
            }
        };

        enum class subrange_kind : bool
        {
            unsized = false,
            sized = true
        };

        template <
            input_or_output_iterator iter,
            sentinel_for<iter> sent = iter,
            subrange_kind kind = sized_sentinel_for<sent, iter> ? subrange_kind::sized : subrange_kind::unsized
        >
            requires (kind == subrange_kind::sized || !sized_sentinel_for<sent, iter>)
        class subrange : public view_interface<subrange<iter, sent, kind>>
        {
          public:

            using iterator = iter;
            using sentinel = sent;

            constexpr subrange() = default;

            constexpr subrange(iter i, sent s)
                : begin_(std::move(i))
                , end_(std::move(s))
            {
            }

            constexpr subrange(iter i, sent s, make_unsigned_t<iter_difference_t<iter>> n)
                requires (kind == subrange_kind::sized)
                : begin_(std::move(i))
                , end_(std::move(s))
                , size_(n)
                , has_size_(true)
            {
            }

            template <borrowed_range r>
                requires (!same_as<remove_cvref_t<r>, subrange>)
                && convertible_to<iterator_t<r>, iter>
                && convertible_to<sentinel_t<r>, sent>
            constexpr subrange(r&& rng)
                : begin_(ranges::begin(rng))
                , end_(ranges::end(rng))
            {
                if constexpr (sized_range<r> && kind == subrange_kind::sized)
                {
                    size_ = static_cast<make_unsigned_t<iter_difference_t<iter>>>(ranges::size(rng));
                    has_size_ = true;
                }
            }

            [[nodiscard]] constexpr auto begin() const -> iter
            {
                return begin_;
            }

            [[nodiscard]] constexpr auto end() const -> sent
            {
                return end_;
            }

            [[nodiscard]] constexpr auto empty() const -> bool
            {
                return begin_ == end_;
            }

            [[nodiscard]] constexpr auto size() const
                requires (kind == subrange_kind::sized)
            {
                if constexpr (sized_sentinel_for<sent, iter>)
                {
                    return static_cast<make_unsigned_t<iter_difference_t<iter>>>(end_ - begin_);
                }
                else
                {
                    return size_;
                }
            }

            [[nodiscard]] constexpr auto next(iter_difference_t<iter> n = 1) const& -> subrange
                requires forward_iterator<iter>
            {
                subrange tmp = *this;
                tmp.advance(n);
                return tmp;
            }

            [[nodiscard]] constexpr auto prev(iter_difference_t<iter> n = 1) const -> subrange
                requires bidirectional_iterator<iter>
            {
                subrange tmp = *this;
                tmp.advance(-n);
                return tmp;
            }

            constexpr auto advance(iter_difference_t<iter> n) -> subrange&
            {
                if (n < 0)
                {
                    ranges::advance(begin_, n);
                }
                else
                {
                    iter_difference_t<iter> const rem = ranges::advance(begin_, n, end_);
                    if (has_size_)
                    {
                        size_ -= static_cast<make_unsigned_t<iter_difference_t<iter>>>(n - rem);
                    }
                }
                return *this;
            }

          private:

            iter begin_ = iter();
            sent end_ = sent();
            make_unsigned_t<iter_difference_t<iter>> size_ = 0u;
            bool has_size_ = false;
        };

        template <input_or_output_iterator iter, sentinel_for<iter> sent>
        subrange(iter, sent) -> subrange<iter, sent>;

        template <borrowed_range r>
        subrange(r&&) -> subrange<
            iterator_t<r>,
            sentinel_t<r>,
            (sized_range<r> || sized_sentinel_for<sentinel_t<r>, iterator_t<r>>)
            ? subrange_kind::sized
            : subrange_kind::unsized
        >;

        template <size_t idx, typename iter, typename sent, subrange_kind kind>
            requires (idx < 2u)
        constexpr auto get(subrange<iter, sent, kind> const& r)
        {
            if constexpr (idx == 0u)
            {
                return r.begin();
            }
            else
            {
                return r.end();
            }
        }

        template <typename iter, typename sent, subrange_kind kind>
        inline constexpr bool enable_borrowed_range<subrange<iter, sent, kind>> = true;

        template <range r>
        using borrowed_subrange_t = conditional_t<
            borrowed_range<r>,
            subrange<iterator_t<r>, sentinel_t<r>>,
            dangling
        >;
    }

    template <typename iter, typename sent, ranges::subrange_kind kind>
    struct tuple_size<ranges::subrange<iter, sent, kind>> : integral_constant<size_t, 2u>
    {
    };

    template <typename iter, typename sent, ranges::subrange_kind kind>
    struct tuple_element<0u, ranges::subrange<iter, sent, kind>>
    {
        using type = iter;
    };

    template <typename iter, typename sent, ranges::subrange_kind kind>
    struct tuple_element<1u, ranges::subrange<iter, sent, kind>>
    {
        using type = sent;
    };

    template <typename t, size_t extent_v = dynamic_extent>
    class span
    {
      public:

        using element_type = t;
        using value_type = remove_cv_t<t>;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using pointer = t*;
        using const_pointer = t const*;
        using reference = t&;
        using const_reference = t const&;
        using iterator = t*;
        using const_iterator = t const*;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        static constexpr size_t extent = extent_v;

        constexpr span() noexcept
            requires (extent_v == dynamic_extent || extent_v == 0u)
        = default;

        template <contiguous_iterator it>
            requires is_convertible_v<remove_reference_t<iter_reference_t<it>> (*)[], t (*)[]>
        constexpr span(it first, size_type count) noexcept
            : storage_(to_address(first), count)
        {
        }

        template <contiguous_iterator it, sized_sentinel_for<it> end_it>
            requires (!is_convertible_v<end_it, size_type>)
            && is_convertible_v<remove_reference_t<iter_reference_t<it>> (*)[], t (*)[]>
        constexpr span(it first, end_it last) noexcept
            : storage_(to_address(first), static_cast<size_type>(last - first))
        {
        }

        template <size_t n>
            requires (extent_v == dynamic_extent || extent_v == n)
        constexpr span(type_identity_t<t> (&arr)[n]) noexcept
            : storage_(arr, n)
        {
        }

        template <typename u, size_t n>
            requires (extent_v == dynamic_extent || extent_v == n)
            && is_convertible_v<u (*)[], t (*)[]>
        constexpr span(array<u, n>& arr) noexcept
            : storage_(arr.data(), n)
        {
        }

        template <typename u, size_t n>
            requires (extent_v == dynamic_extent || extent_v == n)
            && is_convertible_v<u const (*)[], t (*)[]>
        constexpr span(array<u, n> const& arr) noexcept
            : storage_(arr.data(), n)
        {
        }

        constexpr span(initializer_list<value_type> il) noexcept
            requires is_const_v<t> && (extent_v == dynamic_extent)
            : storage_(il.begin(), il.size())
        {
        }

        template <ranges::contiguous_range r>
            requires ranges::sized_range<r>
            && (!is_same_v<remove_cvref_t<r>, span>)
            && (!is_array_v<remove_cvref_t<r>>)
            && (ranges::borrowed_range<r> || is_const_v<t>)
            && is_convertible_v<remove_reference_t<ranges::range_reference_t<r>> (*)[], t (*)[]>
        constexpr span(r&& rng)
            : storage_(ranges::data(rng), static_cast<size_type>(ranges::size(rng)))
        {
        }

        template <typename u, size_t other_ext>
            requires (extent_v == dynamic_extent || other_ext == dynamic_extent || extent_v == other_ext)
            && is_convertible_v<u (*)[], t (*)[]>
        constexpr span(span<u, other_ext> const& s) noexcept
            : storage_(s.data(), s.size())
        {
        }

        constexpr span(span const&) noexcept = default;
        constexpr auto operator=(span const&) noexcept -> span& = default;

        [[nodiscard]] constexpr auto begin() const noexcept -> iterator
        {
            return storage_.ptr();
        }

        [[nodiscard]] constexpr auto end() const noexcept -> iterator
        {
            return storage_.ptr() + storage_.count();
        }

        [[nodiscard]] constexpr auto cbegin() const noexcept -> const_iterator
        {
            return storage_.ptr();
        }

        [[nodiscard]] constexpr auto cend() const noexcept -> const_iterator
        {
            return storage_.ptr() + storage_.count();
        }

        [[nodiscard]] constexpr auto rbegin() const noexcept -> reverse_iterator
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr auto rend() const noexcept -> reverse_iterator
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr auto crbegin() const noexcept -> const_reverse_iterator
        {
            return const_reverse_iterator(cend());
        }

        [[nodiscard]] constexpr auto crend() const noexcept -> const_reverse_iterator
        {
            return const_reverse_iterator(cbegin());
        }

        [[nodiscard]] constexpr auto front() const noexcept -> reference
        {
            return storage_.ptr()[0u];
        }

        [[nodiscard]] constexpr auto back() const noexcept -> reference
        {
            return storage_.ptr()[storage_.count() - 1u];
        }

        [[nodiscard]] constexpr auto operator[](size_type idx) const noexcept -> reference
        {
            return storage_.ptr()[idx];
        }

        [[nodiscard]] constexpr auto at(size_type idx) const -> reference
        {
            if (idx >= storage_.count())
            {
                throw out_of_range("span::at out of range");
            }
            return storage_.ptr()[idx];
        }

        [[nodiscard]] constexpr auto data() const noexcept -> pointer
        {
            return storage_.ptr();
        }

        [[nodiscard]] constexpr auto size() const noexcept -> size_type
        {
            return storage_.count();
        }

        [[nodiscard]] constexpr auto size_bytes() const noexcept -> size_type
        {
            return storage_.count() * sizeof(element_type);
        }

        [[nodiscard]] constexpr auto empty() const noexcept -> bool
        {
            return storage_.count() == 0u;
        }

        template <size_t count>
        [[nodiscard]] constexpr auto first() const noexcept -> span<element_type, count>
        {
            return span<element_type, count>(storage_.ptr(), count);
        }

        [[nodiscard]] constexpr auto first(size_type count) const noexcept -> span<element_type, dynamic_extent>
        {
            return span<element_type, dynamic_extent>(storage_.ptr(), count);
        }

        template <size_t count>
        [[nodiscard]] constexpr auto last() const noexcept -> span<element_type, count>
        {
            return span<element_type, count>(storage_.ptr() + (storage_.count() - count), count);
        }

        [[nodiscard]] constexpr auto last(size_type count) const noexcept -> span<element_type, dynamic_extent>
        {
            return span<element_type, dynamic_extent>(
                storage_.ptr() + (storage_.count() - count),
                count
            );
        }

        template <size_t offset, size_t count = dynamic_extent>
        [[nodiscard]] constexpr auto subspan() const noexcept
        {
            if constexpr (count != dynamic_extent)
            {
                return span<element_type, count>(storage_.ptr() + offset, count);
            }
            else if constexpr (extent_v != dynamic_extent)
            {
                return span<element_type, extent_v - offset>(
                    storage_.ptr() + offset,
                    extent_v - offset
                );
            }
            else
            {
                return span<element_type, dynamic_extent>(
                    storage_.ptr() + offset,
                    storage_.count() - offset
                );
            }
        }

        [[nodiscard]] constexpr auto subspan(
            size_type offset,
            size_type count = dynamic_extent
        ) const noexcept -> span<element_type, dynamic_extent>
        {
            size_type const len = (count == dynamic_extent) ? (storage_.count() - offset) : count;
            return span<element_type, dynamic_extent>(storage_.ptr() + offset, len);
        }

      private:

        detail::span_storage<t, extent_v> storage_;
    };

    template <typename it, typename end_or_size>
    span(it, end_or_size) -> span<remove_reference_t<iter_reference_t<it>>>;

    template <typename t, size_t n>
    span(t (&)[n]) -> span<t, n>;

    template <typename t, size_t n>
    span(array<t, n>&) -> span<t, n>;

    template <typename t, size_t n>
    span(array<t, n> const&) -> span<t const, n>;

    template <ranges::contiguous_range r>
    span(r&&) -> span<remove_reference_t<ranges::range_reference_t<r>>>;

    static_assert(sizeof(span<int>) == 16u && alignof(span<int>) == 8u);
    static_assert(sizeof(span<int, 4u>) == 8u && alignof(span<int, 4u>) == 8u);

    template <typename t, size_t n>
    [[nodiscard]] inline auto as_bytes(span<t, n> s) noexcept
        -> span<byte const, n == dynamic_extent ? dynamic_extent : sizeof(t) * n>
    {
        return span<byte const, n == dynamic_extent ? dynamic_extent : sizeof(t) * n>(
            reinterpret_cast<byte const*>(s.data()),
            s.size_bytes()
        );
    }

    template <typename t, size_t n>
        requires (!is_const_v<t>)
    [[nodiscard]] inline auto as_writable_bytes(span<t, n> s) noexcept
        -> span<byte, n == dynamic_extent ? dynamic_extent : sizeof(t) * n>
    {
        return span<byte, n == dynamic_extent ? dynamic_extent : sizeof(t) * n>(
            reinterpret_cast<byte*>(s.data()),
            s.size_bytes()
        );
    }

    namespace ranges
    {
        template <typename t, size_t n>
        inline constexpr bool enable_borrowed_range<span<t, n>> = true;

        template <typename t, size_t n>
        inline constexpr bool enable_view<span<t, n>> = true;
    }

    template <typename index_t, size_t... exts>
    class extents
    {
      public:

        using index_type = index_t;
        using size_type = make_unsigned_t<index_t>;
        using rank_type = size_t;

        static constexpr auto rank() noexcept -> rank_type
        {
            return sizeof...(exts);
        }

        static constexpr auto rank_dynamic() noexcept -> rank_type
        {
            size_t cnt = 0u;
            size_t const arr[sizeof...(exts) > 0u ? sizeof...(exts) : 1u] =
            {
                exts...
            };
            for (size_t i = 0u; i < sizeof...(exts); ++i)
            {
                if (arr[i] == dynamic_extent)
                {
                    ++cnt;
                }
            }
            return cnt;
        }

        static constexpr auto static_extent(rank_type r) noexcept -> size_t
        {
            size_t const arr[sizeof...(exts) > 0u ? sizeof...(exts) : 1u] =
            {
                exts...
            };
            return r < sizeof...(exts) ? arr[r] : 0u;
        }

        constexpr extents() noexcept
            : dyn_()
        {
            size_t const arr[sizeof...(exts) > 0u ? sizeof...(exts) : 1u] =
            {
                exts...
            };
            for (size_t i = 0u; i < sizeof...(exts); ++i)
            {
                dyn_[i] = arr[i] == dynamic_extent ? index_t(0) : static_cast<index_t>(arr[i]);
            }
        }

        template <typename... dyn_t>
            requires (sizeof...(dyn_t) == rank_dynamic())
            && (sizeof...(dyn_t) > 0u)
            && (is_convertible_v<dyn_t, index_t> && ...)
        constexpr explicit extents(dyn_t... d) noexcept
            : dyn_()
        {
            size_t const arr[sizeof...(exts) > 0u ? sizeof...(exts) : 1u] =
            {
                exts...
            };
            index_t const vals[sizeof...(dyn_t) > 0u ? sizeof...(dyn_t) : 1u] =
            {
                static_cast<index_t>(d)...
            };
            size_t di = 0u;
            for (size_t i = 0u; i < sizeof...(exts); ++i)
            {
                if (arr[i] == dynamic_extent)
                {
                    dyn_[i] = vals[di++];
                }
                else
                {
                    dyn_[i] = static_cast<index_t>(arr[i]);
                }
            }
        }

        template <typename... all_t>
            requires (sizeof...(all_t) == rank())
            && (sizeof...(all_t) != rank_dynamic())
            && (is_convertible_v<all_t, index_t> && ...)
        constexpr explicit extents(all_t... d) noexcept
            : dyn_()
        {
            index_t const vals[sizeof...(all_t) > 0u ? sizeof...(all_t) : 1u] =
            {
                static_cast<index_t>(d)...
            };
            for (size_t i = 0u; i < sizeof...(exts); ++i)
            {
                dyn_[i] = vals[i];
            }
        }

        [[nodiscard]] constexpr auto extent(rank_type r) const noexcept -> index_type
        {
            return dyn_[r];
        }

        template <typename other_idx, size_t... other_exts>
        friend constexpr auto operator==(
            extents const& a,
            extents<other_idx, other_exts...> const& b
        ) noexcept -> bool
        {
            if (a.rank() != b.rank())
            {
                return false;
            }
            for (size_t i = 0u; i < a.rank(); ++i)
            {
                if (static_cast<size_t>(a.extent(i)) != static_cast<size_t>(b.extent(i)))
                {
                    return false;
                }
            }
            return true;
        }

      private:

        index_type dyn_[sizeof...(exts) > 0u ? sizeof...(exts) : 1u];
    };

    namespace detail
    {
        template <typename index_t, size_t r, size_t... acc>
        struct dextents_builder
        {
            using type = typename dextents_builder<index_t, r - 1u, dynamic_extent, acc...>::type;
        };

        template <typename index_t, size_t... acc>
        struct dextents_builder<index_t, 0u, acc...>
        {
            using type = extents<index_t, acc...>;
        };
    }

    template <typename index_t, size_t rank>
    using dextents = typename detail::dextents_builder<index_t, rank>::type;

    template <size_t rank, typename index_t = size_t>
    using dims = dextents<index_t, rank>;

    struct layout_right
    {
        template <typename extents_t>
        class mapping
        {
          public:

            using extents_type = extents_t;
            using index_type = typename extents_t::index_type;
            using size_type = typename extents_t::size_type;
            using rank_type = typename extents_t::rank_type;
            using layout_type = layout_right;

            constexpr mapping() noexcept = default;

            constexpr mapping(extents_type const& e) noexcept
                : extents_(e)
            {
            }

            [[nodiscard]] constexpr auto extents() const noexcept -> extents_type const&
            {
                return extents_;
            }

            [[nodiscard]] constexpr auto required_span_size() const noexcept -> index_type
            {
                index_type p = 1;
                for (rank_type i = 0u; i < extents_t::rank(); ++i)
                {
                    p *= extents_.extent(i);
                }
                return p;
            }

            template <typename... idx_t>
                requires (sizeof...(idx_t) == extents_t::rank())
            [[nodiscard]] constexpr auto operator()(idx_t... indices) const noexcept -> index_type
            {
                if constexpr (sizeof...(idx_t) == 0u)
                {
                    return index_type(0);
                }
                else
                {
                    index_type const arr[sizeof...(idx_t)] =
                    {
                        static_cast<index_type>(indices)...
                    };
                    index_type off = 0;
                    for (rank_type i = 0u; i < extents_t::rank(); ++i)
                    {
                        off = off * extents_.extent(i) + arr[i];
                    }
                    return off;
                }
            }

            static constexpr auto is_always_unique() noexcept -> bool
            {
                return true;
            }

            static constexpr auto is_always_exhaustive() noexcept -> bool
            {
                return true;
            }

            static constexpr auto is_always_strided() noexcept -> bool
            {
                return true;
            }

            [[nodiscard]] constexpr auto stride(rank_type r) const noexcept -> index_type
            {
                index_type s = 1;
                for (rank_type i = r + 1u; i < extents_t::rank(); ++i)
                {
                    s *= extents_.extent(i);
                }
                return s;
            }

          private:

            extents_type extents_;
        };
    };

    struct layout_left
    {
        template <typename extents_t>
        class mapping
        {
          public:

            using extents_type = extents_t;
            using index_type = typename extents_t::index_type;
            using size_type = typename extents_t::size_type;
            using rank_type = typename extents_t::rank_type;
            using layout_type = layout_left;

            constexpr mapping() noexcept = default;

            constexpr mapping(extents_type const& e) noexcept
                : extents_(e)
            {
            }

            [[nodiscard]] constexpr auto extents() const noexcept -> extents_type const&
            {
                return extents_;
            }

            [[nodiscard]] constexpr auto required_span_size() const noexcept -> index_type
            {
                index_type p = 1;
                for (rank_type i = 0u; i < extents_t::rank(); ++i)
                {
                    p *= extents_.extent(i);
                }
                return p;
            }

            template <typename... idx_t>
                requires (sizeof...(idx_t) == extents_t::rank())
            [[nodiscard]] constexpr auto operator()(idx_t... indices) const noexcept -> index_type
            {
                if constexpr (sizeof...(idx_t) == 0u)
                {
                    return index_type(0);
                }
                else
                {
                    index_type const arr[sizeof...(idx_t)] =
                    {
                        static_cast<index_type>(indices)...
                    };
                    index_type off = 0;
                    index_type st = 1;
                    for (rank_type i = 0u; i < extents_t::rank(); ++i)
                    {
                        off += arr[i] * st;
                        st *= extents_.extent(i);
                    }
                    return off;
                }
            }

            static constexpr auto is_always_unique() noexcept -> bool
            {
                return true;
            }

            static constexpr auto is_always_exhaustive() noexcept -> bool
            {
                return true;
            }

            static constexpr auto is_always_strided() noexcept -> bool
            {
                return true;
            }

            [[nodiscard]] constexpr auto stride(rank_type r) const noexcept -> index_type
            {
                index_type s = 1;
                for (rank_type i = 0u; i < r; ++i)
                {
                    s *= extents_.extent(i);
                }
                return s;
            }

          private:

            extents_type extents_;
        };
    };

    struct layout_stride
    {
        template <typename extents_t>
        class mapping
        {
          public:

            using extents_type = extents_t;
            using index_type = typename extents_t::index_type;
            using size_type = typename extents_t::size_type;
            using rank_type = typename extents_t::rank_type;
            using layout_type = layout_stride;

            constexpr mapping() noexcept
                : extents_()
                , strides_()
            {
            }

            constexpr mapping(
                extents_type const& e,
                index_type const (&st)[extents_t::rank() > 0u ? extents_t::rank() : 1u]
            ) noexcept
                : extents_(e)
                , strides_()
            {
                for (rank_type i = 0u; i < extents_t::rank(); ++i)
                {
                    strides_[i] = st[i];
                }
            }

            template <typename span_t>
                requires requires(span_t const& s)
                {
                    s[0u];
                }
            constexpr mapping(extents_type const& e, span_t const& st) noexcept
                : extents_(e)
                , strides_()
            {
                for (rank_type i = 0u; i < extents_t::rank(); ++i)
                {
                    strides_[i] = static_cast<index_type>(st[i]);
                }
            }

            [[nodiscard]] constexpr auto extents() const noexcept -> extents_type const&
            {
                return extents_;
            }

            [[nodiscard]] constexpr auto stride(rank_type r) const noexcept -> index_type
            {
                return strides_[r];
            }

            [[nodiscard]] constexpr auto required_span_size() const noexcept -> index_type
            {
                if constexpr (extents_t::rank() == 0u)
                {
                    return 1;
                }
                index_type max_off = 0;
                for (rank_type i = 0u; i < extents_t::rank(); ++i)
                {
                    if (extents_.extent(i) == 0)
                    {
                        return 0;
                    }
                    max_off += (extents_.extent(i) - 1) * strides_[i];
                }
                return max_off + 1;
            }

            template <typename... idx_t>
                requires (sizeof...(idx_t) == extents_t::rank())
            [[nodiscard]] constexpr auto operator()(idx_t... indices) const noexcept -> index_type
            {
                if constexpr (sizeof...(idx_t) == 0u)
                {
                    return index_type(0);
                }
                else
                {
                    index_type const arr[sizeof...(idx_t)] =
                    {
                        static_cast<index_type>(indices)...
                    };
                    index_type off = 0;
                    for (rank_type i = 0u; i < extents_t::rank(); ++i)
                    {
                        off += arr[i] * strides_[i];
                    }
                    return off;
                }
            }

          private:

            extents_type extents_;
            index_type strides_[extents_t::rank() > 0u ? extents_t::rank() : 1u];
        };
    };

    template <typename element_t>
    struct default_accessor
    {
        using offset_policy = default_accessor;
        using element_type = element_t;
        using reference = element_t&;
        using data_handle_type = element_t*;

        constexpr default_accessor() noexcept = default;

        template <typename other_t>
            requires is_convertible_v<other_t (*)[], element_t (*)[]>
        constexpr default_accessor(default_accessor<other_t>) noexcept
        {
        }

        [[nodiscard]] constexpr auto access(
            data_handle_type p,
            size_t i
        ) const noexcept -> reference
        {
            return p[i];
        }

        [[nodiscard]] constexpr auto offset(
            data_handle_type p,
            size_t i
        ) const noexcept -> data_handle_type
        {
            return p + i;
        }
    };

    template <typename element_t, size_t byte_alignment>
    struct aligned_accessor
    {
        using offset_policy = default_accessor<element_t>;
        using element_type = element_t;
        using reference = element_t&;
        using data_handle_type = element_t*;

        static constexpr size_t byte_align = byte_alignment;

        constexpr aligned_accessor() noexcept = default;

        template <typename other_t>
            requires is_convertible_v<other_t (*)[], element_t (*)[]>
        constexpr aligned_accessor(aligned_accessor<other_t, byte_alignment>) noexcept
        {
        }

        [[nodiscard]] constexpr auto access(
            data_handle_type p,
            size_t i
        ) const noexcept -> reference
        {
            return assume_aligned<byte_alignment>(p)[i];
        }

        [[nodiscard]] constexpr auto offset(
            data_handle_type p,
            size_t i
        ) const noexcept -> typename offset_policy::data_handle_type
        {
            return assume_aligned<byte_alignment>(p) + i;
        }
    };

    template <
        typename element_t,
        typename extents_t,
        typename layout_t = layout_right,
        typename accessor_t = default_accessor<element_t>
    >
    class mdspan
    {
      public:

        using extents_type = extents_t;
        using layout_type = layout_t;
        using accessor_type = accessor_t;
        using mapping_type = typename layout_t::template mapping<extents_t>;
        using element_type = element_t;
        using value_type = remove_cv_t<element_t>;
        using index_type = typename extents_t::index_type;
        using size_type = typename extents_t::size_type;
        using rank_type = typename extents_t::rank_type;
        using data_handle_type = typename accessor_t::data_handle_type;
        using reference = typename accessor_t::reference;

        static constexpr auto rank() noexcept -> rank_type
        {
            return extents_t::rank();
        }

        static constexpr auto rank_dynamic() noexcept -> rank_type
        {
            return extents_t::rank_dynamic();
        }

        static constexpr auto static_extent(rank_type r) noexcept -> size_t
        {
            return extents_t::static_extent(r);
        }

        constexpr mdspan() = default;

        constexpr explicit mdspan(data_handle_type p)
            : acc_()
            , map_()
            , ptr_(p)
        {
        }

        template <typename... idx_t>
            requires (sizeof...(idx_t) == extents_t::rank_dynamic() || sizeof...(idx_t) == extents_t::rank())
            && (sizeof...(idx_t) > 0u)
            && (is_convertible_v<idx_t, index_type> && ...)
        constexpr mdspan(data_handle_type p, idx_t... exts)
            : acc_()
            , map_(extents_type(exts...))
            , ptr_(p)
        {
        }

        constexpr mdspan(data_handle_type p, extents_type const& ext)
            : acc_()
            , map_(ext)
            , ptr_(p)
        {
        }

        constexpr mdspan(data_handle_type p, mapping_type const& m)
            : acc_()
            , map_(m)
            , ptr_(p)
        {
        }

        constexpr mdspan(data_handle_type p, mapping_type const& m, accessor_type const& a)
            : acc_(a)
            , map_(m)
            , ptr_(p)
        {
        }

        template <typename... idx_t>
            requires (sizeof...(idx_t) == extents_t::rank())
        [[nodiscard]] constexpr auto operator[](idx_t... indices) const -> reference
        {
            return acc_.access(ptr_, static_cast<size_t>(map_(indices...)));
        }

        template <typename... idx_t>
            requires (sizeof...(idx_t) == extents_t::rank())
        [[nodiscard]] constexpr auto at(idx_t... indices) const -> reference
        {
            index_type const arr[sizeof...(idx_t) > 0u ? sizeof...(idx_t) : 1u] =
            {
                static_cast<index_type>(indices)...
            };
            for (rank_type i = 0u; i < extents_t::rank(); ++i)
            {
                if (arr[i] < 0 || arr[i] >= extent(i))
                {
                    throw out_of_range("mdspan::at out of range");
                }
            }
            return acc_.access(ptr_, static_cast<size_t>(map_(indices...)));
        }

        [[nodiscard]] constexpr auto extent(rank_type r) const noexcept -> index_type
        {
            return map_.extents().extent(r);
        }

        [[nodiscard]] constexpr auto stride(rank_type r) const noexcept -> index_type
        {
            return map_.stride(r);
        }

        [[nodiscard]] constexpr auto size() const noexcept -> size_type
        {
            size_type s = 1u;
            for (rank_type i = 0u; i < extents_t::rank(); ++i)
            {
                s *= static_cast<size_type>(extent(i));
            }
            return s;
        }

        [[nodiscard]] constexpr auto empty() const noexcept -> bool
        {
            return size() == 0u;
        }

        [[nodiscard]] constexpr auto data_handle() const noexcept -> data_handle_type
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto mapping() const noexcept -> mapping_type const&
        {
            return map_;
        }

        [[nodiscard]] constexpr auto accessor() const noexcept -> accessor_type const&
        {
            return acc_;
        }

        [[nodiscard]] constexpr auto extents() const noexcept -> extents_type const&
        {
            return map_.extents();
        }

      private:

        accessor_type acc_ = accessor_type();
        mapping_type map_ = mapping_type();
        data_handle_type ptr_ = nullptr;
    };

    template <typename element_t, size_t n>
    mdspan(element_t (&)[n]) -> mdspan<element_t, extents<size_t, n>>;

    template <typename element_t, typename... idx_t>
        requires (sizeof...(idx_t) > 0u) && (is_integral_v<idx_t> && ...)
    mdspan(element_t*, idx_t...) -> mdspan<element_t, dextents<size_t, sizeof...(idx_t)>>;

    template <typename element_t, typename extents_t>
    mdspan(element_t*, extents_t const&) -> mdspan<element_t, extents_t>;

    template <typename element_t, typename mapping_t>
    mdspan(element_t*, mapping_t const&) -> mdspan<
        element_t,
        typename mapping_t::extents_type,
        typename mapping_t::layout_type
    >;

    struct full_extent_t
    {
        explicit full_extent_t() = default;
    };

    inline constexpr full_extent_t full_extent = full_extent_t();

    template <typename off_t, typename ext_t, typename stride_t>
    struct strided_slice
    {
        using offset_type = off_t;
        using extent_type = ext_t;
        using stride_type = stride_t;

        off_t offset = off_t();
        ext_t extent = ext_t();
        stride_t stride = stride_t();
    };

    namespace detail
    {
        template <size_t i, typename mdspan_t, typename slice_t>
        constexpr auto slice_offset(mdspan_t const& m, slice_t const& s) noexcept -> size_t
        {
            if constexpr (is_same_v<remove_cvref_t<slice_t>, full_extent_t>)
            {
                (void)m;
                (void)s;
                return 0u;
            }
            else if constexpr (is_integral_v<remove_cvref_t<slice_t>>)
            {
                (void)m;
                return static_cast<size_t>(s);
            }
            else
            {
                (void)m;
                return static_cast<size_t>(s.offset);
            }
        }

        template <size_t i, typename mdspan_t, typename slice_t>
        constexpr auto slice_extent(mdspan_t const& m, slice_t const& s) noexcept -> size_t
        {
            if constexpr (is_same_v<remove_cvref_t<slice_t>, full_extent_t>)
            {
                (void)s;
                return static_cast<size_t>(m.extent(i));
            }
            else
            {
                (void)m;
                return static_cast<size_t>(s.extent);
            }
        }

        template <size_t i, typename mdspan_t, typename slice_t>
        constexpr auto slice_stride(mdspan_t const& m, slice_t const& s) noexcept -> size_t
        {
            if constexpr (is_same_v<remove_cvref_t<slice_t>, full_extent_t>)
            {
                (void)s;
                return static_cast<size_t>(m.stride(i));
            }
            else
            {
                return static_cast<size_t>(m.stride(i)) * static_cast<size_t>(s.stride);
            }
        }

        template <typename... slices_t>
        inline constexpr size_t sub_rank = ((!is_integral_v<remove_cvref_t<slices_t>>) + ... + 0u);
    }

    template <typename elem_t, typename ext_t, typename layout_t, typename acc_t, typename... slice_t>
    [[nodiscard]] constexpr auto submdspan(
        mdspan<elem_t, ext_t, layout_t, acc_t> const& src,
        slice_t... slices
    )
    {
        constexpr size_t r = detail::sub_rank<slice_t...>;
        using sub_ext_t = dextents<size_t, r>;
        using sub_map_t = typename layout_stride::template mapping<sub_ext_t>;

        size_t offsets[sizeof...(slice_t) > 0u ? sizeof...(slice_t) : 1u];
        size_t new_exts[r > 0u ? r : 1u];
        size_t new_strides[r > 0u ? r : 1u];
        for (size_t i = 0u; i < (sizeof...(slice_t) > 0u ? sizeof...(slice_t) : 1u); ++i)
        {
            offsets[i] = 0u;
        }
        for (size_t i = 0u; i < (r > 0u ? r : 1u); ++i)
        {
            new_exts[i] = 0u;
            new_strides[i] = 0u;
        }

        size_t dim = 0u;
        size_t out_dim = 0u;
        auto process = [&]<typename s_t>(s_t const& s)
        {
            offsets[dim] = detail::slice_offset<0u>(src, s);
            if constexpr (!is_integral_v<remove_cvref_t<s_t>>)
            {
                if constexpr (is_same_v<remove_cvref_t<s_t>, full_extent_t>)
                {
                    new_exts[out_dim] = static_cast<size_t>(src.extent(dim));
                    new_strides[out_dim] = static_cast<size_t>(src.stride(dim));
                }
                else
                {
                    new_exts[out_dim] = static_cast<size_t>(s.extent);
                    new_strides[out_dim] = static_cast<size_t>(src.stride(dim))
                        * static_cast<size_t>(s.stride);
                }
                ++out_dim;
            }
            ++dim;
        };
        (process(slices), ...);

        size_t base_off = 0u;
        for (size_t i = 0u; i < sizeof...(slice_t); ++i)
        {
            base_off += offsets[i] * static_cast<size_t>(src.stride(i));
        }

        sub_ext_t ext;
        if constexpr (r > 0u)
        {
            auto make_ext = [&]<size_t... is>(index_sequence<is...>)
            {
                return sub_ext_t(new_exts[is]...);
            };
            ext = make_ext(make_index_sequence<r>());
        }
        sub_map_t map(ext, new_strides);
        auto ptr = src.accessor().offset(src.data_handle(), base_off);
        return mdspan<elem_t, sub_ext_t, layout_stride>(ptr, map);
    }

    template <typename elem_t, typename ext_t, typename layout_t, typename acc_t, typename val_t>
    constexpr void fill(mdspan<elem_t, ext_t, layout_t, acc_t> dst, val_t const& value)
    {
        constexpr size_t r = ext_t::rank();
        if constexpr (r == 0u)
        {
            dst[] = value;
        }
        else if constexpr (r == 1u)
        {
            for (typename ext_t::index_type i = 0; i < dst.extent(0u); ++i)
            {
                dst[i] = value;
            }
        }
        else if constexpr (r == 2u)
        {
            for (typename ext_t::index_type i = 0; i < dst.extent(0u); ++i)
            {
                for (typename ext_t::index_type j = 0; j < dst.extent(1u); ++j)
                {
                    dst[i, j] = value;
                }
            }
        }
        else
        {
            using idx_t = typename ext_t::index_type;
            idx_t coords[r];
            for (size_t k = 0u; k < r; ++k)
            {
                coords[k] = 0;
            }
            size_t total = static_cast<size_t>(dst.size());
            for (size_t step = 0u; step < total; ++step)
            {
                [&]<size_t... is>(index_sequence<is...>)
                {
                    dst[coords[is]...] = value;
                }(make_index_sequence<r>());
                for (size_t k = r; k > 0u; --k)
                {
                    size_t idx = k - 1u;
                    ++coords[idx];
                    if (coords[idx] < dst.extent(idx))
                    {
                        break;
                    }
                    coords[idx] = 0;
                }
            }
        }
    }

    template <
        typename e1,
        typename x1,
        typename l1,
        typename a1,
        typename e2,
        typename x2,
        typename l2,
        typename a2
    >
        requires (x1::rank() == x2::rank())
    constexpr void copy(
        mdspan<e1, x1, l1, a1> src,
        mdspan<e2, x2, l2, a2> dst
    )
    {
        constexpr size_t r = x1::rank();
        if constexpr (r == 0u)
        {
            dst[] = src[];
        }
        else if constexpr (r == 1u)
        {
            for (typename x1::index_type i = 0; i < src.extent(0u); ++i)
            {
                dst[i] = src[i];
            }
        }
        else if constexpr (r == 2u)
        {
            for (typename x1::index_type i = 0; i < src.extent(0u); ++i)
            {
                for (typename x1::index_type j = 0; j < src.extent(1u); ++j)
                {
                    dst[i, j] = src[i, j];
                }
            }
        }
        else
        {
            using idx_t = typename x1::index_type;
            idx_t coords[r];
            for (size_t k = 0u; k < r; ++k)
            {
                coords[k] = 0;
            }
            size_t total = static_cast<size_t>(src.size());
            for (size_t step = 0u; step < total; ++step)
            {
                [&]<size_t... is>(index_sequence<is...>)
                {
                    dst[coords[is]...] = src[coords[is]...];
                }(make_index_sequence<r>());
                for (size_t k = r; k > 0u; --k)
                {
                    size_t idx = k - 1u;
                    ++coords[idx];
                    if (coords[idx] < src.extent(idx))
                    {
                        break;
                    }
                    coords[idx] = 0;
                }
            }
        }
    }

    namespace ranges
    {
        template <typename derived>
        struct range_adaptor_closure
        {
            template <viewable_range r>
                requires invocable<derived const&, r>
            friend constexpr auto operator|(r&& rng, derived const& self)
            {
                return self(forward<r>(rng));
            }
        };

        template <typename c1, typename c2>
        struct pipe_closure : range_adaptor_closure<pipe_closure<c1, c2>>
        {
            c1 first_;
            c2 second_;

            constexpr pipe_closure(c1 a, c2 b)
                : first_(std::move(a))
                , second_(std::move(b))
            {
            }

            template <viewable_range r>
            constexpr auto operator()(r&& rng) const
            {
                return second_(first_(forward<r>(rng)));
            }
        };

        template <typename c1, typename c2>
            requires derived_from<remove_cvref_t<c1>, range_adaptor_closure<remove_cvref_t<c1>>>
            && derived_from<remove_cvref_t<c2>, range_adaptor_closure<remove_cvref_t<c2>>>
        constexpr auto operator|(c1&& a, c2&& b)
        {
            return pipe_closure<remove_cvref_t<c1>, remove_cvref_t<c2>>(
                forward<c1>(a),
                forward<c2>(b)
            );
        }

        template <typename t>
            requires is_object_v<t>
        class empty_view : public view_interface<empty_view<t>>
        {
          public:

            static constexpr auto begin() noexcept -> t*
            {
                return nullptr;
            }

            static constexpr auto end() noexcept -> t*
            {
                return nullptr;
            }

            static constexpr auto data() noexcept -> t*
            {
                return nullptr;
            }

            static constexpr auto size() noexcept -> size_t
            {
                return 0u;
            }

            static constexpr auto empty() noexcept -> bool
            {
                return true;
            }
        };

        template <typename t>
        inline constexpr bool enable_borrowed_range<empty_view<t>> = true;

        template <move_constructible t>
            requires is_object_v<t>
        class single_view : public view_interface<single_view<t>>
        {
          public:

            constexpr single_view() = default;

            constexpr explicit single_view(t const& val)
                : val_(val)
            {
            }

            constexpr explicit single_view(t&& val)
                : val_(std::move(val))
            {
            }

            template <typename... args>
                requires constructible_from<t, args...>
            constexpr explicit single_view(in_place_t, args&&... a)
                : val_(forward<args>(a)...)
            {
            }

            [[nodiscard]] constexpr auto begin() noexcept -> t*
            {
                return addressof(val_);
            }

            [[nodiscard]] constexpr auto end() noexcept -> t*
            {
                return addressof(val_) + 1;
            }

            [[nodiscard]] constexpr auto begin() const noexcept -> t const*
            {
                return addressof(val_);
            }

            [[nodiscard]] constexpr auto end() const noexcept -> t const*
            {
                return addressof(val_) + 1;
            }

            [[nodiscard]] static constexpr auto size() noexcept -> size_t
            {
                return 1u;
            }

            [[nodiscard]] constexpr auto data() noexcept -> t*
            {
                return addressof(val_);
            }

            [[nodiscard]] constexpr auto data() const noexcept -> t const*
            {
                return addressof(val_);
            }

          private:

            t val_ = t();
        };

        template <weakly_incrementable w, semiregular bound = unreachable_sentinel_t>
        class iota_view : public view_interface<iota_view<w, bound>>
        {
          public:

            struct iterator
            {
                using iterator_concept = conditional_t<
                    integral<w>,
                    random_access_iterator_tag,
                    bidirectional_iterator_tag
                >;
                using iterator_category = input_iterator_tag;
                using value_type = w;
                using difference_type = conditional_t<
                    integral<w>,
                    ptrdiff_t,
                    iter_difference_t<w>
                >;

                w current_ = w();

                constexpr iterator() = default;

                constexpr explicit iterator(w val)
                    : current_(std::move(val))
                {
                }

                [[nodiscard]] constexpr auto operator*() const noexcept -> w
                {
                    return current_;
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                {
                    --current_;
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                {
                    iterator tmp = *this;
                    --(*this);
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) -> iterator&
                    requires integral<w>
                {
                    current_ = static_cast<w>(current_ + n);
                    return *this;
                }

                constexpr auto operator-=(difference_type n) -> iterator&
                    requires integral<w>
                {
                    current_ = static_cast<w>(current_ - n);
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type n) const -> w
                    requires integral<w>
                {
                    return static_cast<w>(current_ + n);
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires integral<w>
                {
                    i += n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type n,
                    iterator i
                ) -> iterator
                    requires integral<w>
                {
                    return i + n;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires integral<w>
                {
                    i -= n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) -> difference_type
                    requires integral<w>
                {
                    return static_cast<difference_type>(a.current_)
                        - static_cast<difference_type>(b.current_);
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.current_ == b.current_;
                }

                [[nodiscard]] friend constexpr auto operator<=>(
                    iterator const& a,
                    iterator const& b
                )
                    requires totally_ordered<w>
                {
                    return a.current_ <=> b.current_;
                }
            };

            struct sentinel
            {
                bound bound_ = bound();

                constexpr sentinel() = default;

                constexpr explicit sentinel(bound b)
                    : bound_(std::move(b))
                {
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& x,
                    sentinel const& y
                ) -> bool
                {
                    return x.current_ == y.bound_;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& x,
                    sentinel const& y
                ) -> iter_difference_t<iterator>
                    requires sized_sentinel_for<bound, w>
                {
                    return static_cast<iter_difference_t<iterator>>(x.current_ - y.bound_);
                }

                [[nodiscard]] friend constexpr auto operator-(
                    sentinel const& y,
                    iterator const& x
                ) -> iter_difference_t<iterator>
                    requires sized_sentinel_for<bound, w>
                {
                    return -(x - y);
                }
            };

            constexpr iota_view() = default;

            constexpr explicit iota_view(w val)
                : value_(std::move(val))
            {
            }

            constexpr iota_view(w val, bound b)
                : value_(std::move(val))
                , bound_(std::move(b))
            {
            }

            [[nodiscard]] constexpr auto begin() const -> iterator
            {
                return iterator(value_);
            }

            [[nodiscard]] constexpr auto end() const
            {
                if constexpr (same_as<bound, unreachable_sentinel_t>)
                {
                    return unreachable_sentinel;
                }
                else if constexpr (same_as<w, bound>)
                {
                    return iterator(bound_);
                }
                else
                {
                    return sentinel(bound_);
                }
            }

            [[nodiscard]] constexpr auto size() const
                requires (!same_as<bound, unreachable_sentinel_t>)
                && (integral<w> || sized_sentinel_for<bound, w>)
            {
                if constexpr (integral<w> && integral<bound>)
                {
                    using u_t = make_unsigned_t<w>;
                    return bound_ > value_
                        ? static_cast<u_t>(bound_) - static_cast<u_t>(value_)
                        : u_t(0);
                }
                else
                {
                    return static_cast<size_t>(bound_ - value_);
                }
            }

          private:

            w value_ = w();
            bound bound_ = bound();
        };

        template <typename w, typename b>
        iota_view(w, b) -> iota_view<w, b>;

        template <weakly_incrementable w, semiregular bound>
        inline constexpr bool enable_borrowed_range<iota_view<w, bound>> = true;

        template <move_constructible t, semiregular bound = unreachable_sentinel_t>
        class repeat_view : public view_interface<repeat_view<t, bound>>
        {
          public:

            struct iterator
            {
                using iterator_concept = random_access_iterator_tag;
                using iterator_category = random_access_iterator_tag;
                using value_type = t;
                using difference_type = ptrdiff_t;

                t const* value_ = nullptr;
                difference_type current_ = 0;

                constexpr iterator() = default;

                constexpr iterator(t const* v, difference_type c) noexcept
                    : value_(v)
                    , current_(c)
                {
                }

                [[nodiscard]] constexpr auto operator*() const noexcept -> t const&
                {
                    return *value_;
                }

                constexpr auto operator++() noexcept -> iterator&
                {
                    ++current_;
                    return *this;
                }

                constexpr auto operator++(int) noexcept -> iterator
                {
                    iterator tmp = *this;
                    ++current_;
                    return tmp;
                }

                constexpr auto operator--() noexcept -> iterator&
                {
                    --current_;
                    return *this;
                }

                constexpr auto operator--(int) noexcept -> iterator
                {
                    iterator tmp = *this;
                    --current_;
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) noexcept -> iterator&
                {
                    current_ += n;
                    return *this;
                }

                constexpr auto operator-=(difference_type n) noexcept -> iterator&
                {
                    current_ -= n;
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type) const noexcept -> t const&
                {
                    return *value_;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type n
                ) noexcept -> iterator
                {
                    i += n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type n,
                    iterator i
                ) noexcept -> iterator
                {
                    return i + n;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type n
                ) noexcept -> iterator
                {
                    i -= n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) noexcept -> difference_type
                {
                    return a.current_ - b.current_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) noexcept -> bool
                {
                    return a.current_ == b.current_;
                }

                [[nodiscard]] friend constexpr auto operator<=>(
                    iterator const& a,
                    iterator const& b
                ) noexcept
                {
                    return a.current_ <=> b.current_;
                }
            };

            constexpr repeat_view() = default;

            constexpr explicit repeat_view(t const& val, bound b = bound())
                : value_(val)
                , bound_(std::move(b))
            {
            }

            constexpr explicit repeat_view(t&& val, bound b = bound())
                : value_(std::move(val))
                , bound_(std::move(b))
            {
            }

            [[nodiscard]] constexpr auto begin() const -> iterator
            {
                return iterator(addressof(value_), 0);
            }

            [[nodiscard]] constexpr auto end() const
            {
                if constexpr (same_as<bound, unreachable_sentinel_t>)
                {
                    return unreachable_sentinel;
                }
                else
                {
                    return iterator(addressof(value_), static_cast<ptrdiff_t>(bound_));
                }
            }

            [[nodiscard]] constexpr auto size() const
                requires (!same_as<bound, unreachable_sentinel_t>)
            {
                return static_cast<make_unsigned_t<bound>>(bound_);
            }

          private:

            t value_ = t();
            bound bound_ = bound();
        };

        template <typename t, typename b>
        repeat_view(t, b) -> repeat_view<t, b>;

        template <typename t>
        repeat_view(t) -> repeat_view<t, unreachable_sentinel_t>;

        template <range r>
            requires is_object_v<r>
        class ref_view : public view_interface<ref_view<r>>
        {
          public:

            constexpr ref_view(r& rng) noexcept
                : rng_(addressof(rng))
            {
            }

            [[nodiscard]] constexpr auto base() const -> r&
            {
                return *rng_;
            }

            [[nodiscard]] constexpr auto begin() const -> iterator_t<r>
            {
                return ranges::begin(*rng_);
            }

            [[nodiscard]] constexpr auto end() const -> sentinel_t<r>
            {
                return ranges::end(*rng_);
            }

            [[nodiscard]] constexpr auto empty() const -> bool
                requires requires
                {
                    ranges::empty(*rng_);
                }
            {
                return ranges::empty(*rng_);
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<r>
            {
                return ranges::size(*rng_);
            }

            [[nodiscard]] constexpr auto data() const
                requires contiguous_range<r>
            {
                return ranges::data(*rng_);
            }

          private:

            r* rng_ = nullptr;
        };

        template <typename r>
        ref_view(r&) -> ref_view<r>;

        template <typename t>
        inline constexpr bool enable_borrowed_range<ref_view<t>> = true;

        template <range r>
            requires movable<r> && (!detail::is_init_list_v<remove_cvref_t<r>>)
        class owning_view : public view_interface<owning_view<r>>
        {
          public:

            constexpr owning_view() = default;

            constexpr owning_view(r&& rng) noexcept(is_nothrow_move_constructible_v<r>)
                : rng_(std::move(rng))
            {
            }

            owning_view(owning_view&&) = default;
            auto operator=(owning_view&&) -> owning_view& = default;
            owning_view(owning_view const&) = delete;
            auto operator=(owning_view const&) -> owning_view& = delete;

            [[nodiscard]] constexpr auto base() & noexcept -> r&
            {
                return rng_;
            }

            [[nodiscard]] constexpr auto base() const& noexcept -> r const&
            {
                return rng_;
            }

            constexpr auto base() && noexcept -> r&&
            {
                return std::move(rng_);
            }

            [[nodiscard]] constexpr auto begin() -> iterator_t<r>
            {
                return ranges::begin(rng_);
            }

            [[nodiscard]] constexpr auto end() -> sentinel_t<r>
            {
                return ranges::end(rng_);
            }

            [[nodiscard]] constexpr auto begin() const -> iterator_t<r const>
                requires range<r const>
            {
                return ranges::begin(rng_);
            }

            [[nodiscard]] constexpr auto end() const -> sentinel_t<r const>
                requires range<r const>
            {
                return ranges::end(rng_);
            }

            [[nodiscard]] constexpr auto empty() -> bool
                requires requires
                {
                    ranges::empty(rng_);
                }
            {
                return ranges::empty(rng_);
            }

            [[nodiscard]] constexpr auto empty() const -> bool
                requires requires
                {
                    ranges::empty(rng_);
                }
            {
                return ranges::empty(rng_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<r>
            {
                return ranges::size(rng_);
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<r const>
            {
                return ranges::size(rng_);
            }

            [[nodiscard]] constexpr auto data()
                requires contiguous_range<r>
            {
                return ranges::data(rng_);
            }

            [[nodiscard]] constexpr auto data() const
                requires contiguous_range<r const>
            {
                return ranges::data(rng_);
            }

          private:

            r rng_;
        };

        template <typename t>
        inline constexpr bool enable_borrowed_range<owning_view<t>> = enable_borrowed_range<t>;

        namespace views_detail
        {
            struct all_fn : range_adaptor_closure<all_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    if constexpr (view<remove_cvref_t<r>>)
                    {
                        return forward<r>(rng);
                    }
                    else if constexpr (is_lvalue_reference_v<r>)
                    {
                        return ref_view<remove_reference_t<r>>(rng);
                    }
                    else
                    {
                        return owning_view<remove_cvref_t<r>>(forward<r>(rng));
                    }
                }
            };
        }

        namespace views
        {
            inline constexpr views_detail::all_fn all = views_detail::all_fn();

            template <viewable_range r>
            using all_t = decltype(all(declval<r>()));
        }

        template <input_range v, copy_constructible f>
            requires view<v>
        class transform_view : public view_interface<transform_view<v, f>>
        {
          public:

            template <bool is_const>
            class iterator
            {
              public:

                using base_t = conditional_t<is_const, v const, v>;
                using iter_t = iterator_t<base_t>;
                using parent_t = conditional_t<is_const, transform_view const, transform_view>;
                using iterator_concept = conditional_t<
                    random_access_range<base_t>,
                    random_access_iterator_tag,
                    conditional_t<
                        bidirectional_range<base_t>,
                        bidirectional_iterator_tag,
                        conditional_t<
                            forward_range<base_t>,
                            forward_iterator_tag,
                            input_iterator_tag
                        >
                    >
                >;
                using iterator_category = input_iterator_tag;
                using difference_type = range_difference_t<base_t>;
                using value_type = remove_cvref_t<invoke_result_t<f&, range_reference_t<base_t>>>;

                constexpr iterator() = default;

                constexpr iterator(parent_t* p, iter_t current)
                    : current_(std::move(current))
                    , parent_(p)
                {
                }

                [[nodiscard]] constexpr auto base() const& noexcept -> iter_t const&
                {
                    return current_;
                }

                constexpr auto base() && -> iter_t
                {
                    return std::move(current_);
                }

                [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
                {
                    return invoke(parent_->fn_, *current_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++current_;
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                    requires bidirectional_range<base_t>
                {
                    --current_;
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                    requires bidirectional_range<base_t>
                {
                    iterator tmp = *this;
                    --current_;
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) -> iterator&
                    requires random_access_range<base_t>
                {
                    current_ += n;
                    return *this;
                }

                constexpr auto operator-=(difference_type n) -> iterator&
                    requires random_access_range<base_t>
                {
                    current_ -= n;
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type n) const -> decltype(auto)
                    requires random_access_range<base_t>
                {
                    return invoke(parent_->fn_, current_[n]);
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires random_access_range<base_t>
                {
                    i += n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type n,
                    iterator i
                ) -> iterator
                    requires random_access_range<base_t>
                {
                    return i + n;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires random_access_range<base_t>
                {
                    i -= n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) -> difference_type
                    requires sized_sentinel_for<iter_t, iter_t>
                {
                    return a.current_ - b.current_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                    requires equality_comparable<iter_t>
                {
                    return a.current_ == b.current_;
                }

                [[nodiscard]] friend constexpr auto operator<=>(
                    iterator const& a,
                    iterator const& b
                )
                    requires three_way_comparable<iter_t>
                {
                    return a.current_ <=> b.current_;
                }

              private:

                template <bool>
                friend class sentinel;

                iter_t current_ = iter_t();
                parent_t* parent_ = nullptr;
            };

            template <bool is_const>
            class sentinel
            {
              public:

                using base_t = conditional_t<is_const, v const, v>;
                using sent_t = sentinel_t<base_t>;

                constexpr sentinel() = default;

                constexpr explicit sentinel(sent_t end)
                    : end_(std::move(end))
                {
                }

                [[nodiscard]] constexpr auto base() const -> sent_t
                {
                    return end_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator<is_const> const& x,
                    sentinel const& y
                ) -> bool
                {
                    return x.current_ == y.end_;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator<is_const> const& x,
                    sentinel const& y
                ) -> range_difference_t<base_t>
                    requires sized_sentinel_for<sent_t, iterator_t<base_t>>
                {
                    return x.current_ - y.end_;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    sentinel const& y,
                    iterator<is_const> const& x
                ) -> range_difference_t<base_t>
                    requires sized_sentinel_for<sent_t, iterator_t<base_t>>
                {
                    return y.end_ - x.current_;
                }

              private:

                sent_t end_ = sent_t();
            };

            constexpr transform_view() = default;

            constexpr transform_view(v base, f fn)
                : base_(std::move(base))
                , fn_(std::move(fn))
            {
            }

            [[nodiscard]] constexpr auto base() const& -> v const&
            {
                return base_;
            }

            constexpr auto base() && -> v
            {
                return std::move(base_);
            }

            [[nodiscard]] constexpr auto begin() -> iterator<false>
            {
                return iterator<false>(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (common_range<v>)
                {
                    return iterator<false>(this, ranges::end(base_));
                }
                else
                {
                    return sentinel<false>(ranges::end(base_));
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<v const>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
            mutable f fn_ = f();
        };

        template <typename r, typename f>
        transform_view(r&&, f) -> transform_view<views::all_t<r>, f>;

        template <input_range v, indirect_unary_predicate<iterator_t<v>> pred>
            requires view<v> && is_object_v<pred>
        class filter_view : public view_interface<filter_view<v, pred>>
        {
          public:

            class iterator
            {
              public:

                using iter_t = iterator_t<v>;
                using iterator_concept = conditional_t<
                    bidirectional_range<v>,
                    bidirectional_iterator_tag,
                    conditional_t<
                        forward_range<v>,
                        forward_iterator_tag,
                        input_iterator_tag
                    >
                >;
                using iterator_category = input_iterator_tag;
                using value_type = range_value_t<v>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(filter_view* p, iter_t current)
                    : current_(std::move(current))
                    , parent_(p)
                {
                }

                [[nodiscard]] constexpr auto base() const& noexcept -> iter_t const&
                {
                    return current_;
                }

                constexpr auto base() && -> iter_t
                {
                    return std::move(current_);
                }

                [[nodiscard]] constexpr auto operator*() const -> range_reference_t<v>
                {
                    return *current_;
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    auto end_it = ranges::end(parent_->base_);
                    while (current_ != end_it && !invoke(parent_->pred_, *current_))
                    {
                        ++current_;
                    }
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                    requires bidirectional_range<v>
                {
                    do
                    {
                        --current_;
                    }
                    while (!invoke(parent_->pred_, *current_));
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                    requires bidirectional_range<v>
                {
                    iterator tmp = *this;
                    --(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                    requires equality_comparable<iter_t>
                {
                    return a.current_ == b.current_;
                }

              private:

                friend class filter_view;

                iter_t current_ = iter_t();
                filter_view* parent_ = nullptr;
            };

            class sentinel
            {
              public:

                constexpr sentinel() = default;

                constexpr explicit sentinel(sentinel_t<v> end)
                    : end_(std::move(end))
                {
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& x,
                    sentinel const& y
                ) -> bool
                {
                    return x.base() == y.end_;
                }

              private:

                sentinel_t<v> end_ = sentinel_t<v>();
            };

            constexpr filter_view() = default;

            constexpr filter_view(v base, pred p)
                : base_(std::move(base))
                , pred_(std::move(p))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                auto it = ranges::begin(base_);
                auto end_it = ranges::end(base_);
                while (it != end_it && !invoke(pred_, *it))
                {
                    ++it;
                }
                return iterator(this, std::move(it));
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (common_range<v>)
                {
                    return iterator(this, ranges::end(base_));
                }
                else
                {
                    return sentinel(ranges::end(base_));
                }
            }

          private:

            v base_ = v();
            pred pred_ = pred();
        };

        template <typename r, typename p>
        filter_view(r&&, p) -> filter_view<views::all_t<r>, p>;

        template <view v>
        class take_view : public view_interface<take_view<v>>
        {
          public:

            constexpr take_view() = default;

            constexpr take_view(v base, range_difference_t<v> count)
                : base_(std::move(base))
                , count_(count)
            {
            }

            [[nodiscard]] constexpr auto base() const& -> v const&
            {
                return base_;
            }

            constexpr auto base() && -> v
            {
                return std::move(base_);
            }

            [[nodiscard]] constexpr auto begin()
            {
                if constexpr (sized_range<v>)
                {
                    if constexpr (random_access_range<v>)
                    {
                        return ranges::begin(base_);
                    }
                    else
                    {
                        auto sz = static_cast<range_difference_t<v>>(size());
                        return counted_iterator<iterator_t<v>>(ranges::begin(base_), sz);
                    }
                }
                else
                {
                    return counted_iterator<iterator_t<v>>(ranges::begin(base_), count_);
                }
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (sized_range<v> && random_access_range<v>)
                {
                    return ranges::begin(base_) + static_cast<range_difference_t<v>>(size());
                }
                else
                {
                    return default_sentinel;
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const n = ranges::size(base_);
                auto const c = static_cast<decltype(n)>(count_);
                return n < c ? n : c;
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<v const>
            {
                auto const n = ranges::size(base_);
                auto const c = static_cast<decltype(n)>(count_);
                return n < c ? n : c;
            }

          private:

            v base_ = v();
            range_difference_t<v> count_ = 0;
        };

        template <typename r>
        take_view(r&&, range_difference_t<r>) -> take_view<views::all_t<r>>;

        template <view v, typename pred>
        class take_while_view : public view_interface<take_while_view<v, pred>>
        {
          public:

            class sentinel
            {
              public:

                constexpr sentinel() = default;

                constexpr sentinel(sentinel_t<v> end, pred* p)
                    : end_(std::move(end))
                    , pred_(p)
                {
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator_t<v> const& x,
                    sentinel const& y
                ) -> bool
                {
                    return x == y.end_ || !invoke(*y.pred_, *x);
                }

              private:

                sentinel_t<v> end_ = sentinel_t<v>();
                pred* pred_ = nullptr;
            };

            constexpr take_while_view() = default;

            constexpr take_while_view(v base, pred p)
                : base_(std::move(base))
                , pred_(std::move(p))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator_t<v>
            {
                return ranges::begin(base_);
            }

            [[nodiscard]] constexpr auto end() -> sentinel
            {
                return sentinel(ranges::end(base_), addressof(pred_));
            }

          private:

            v base_ = v();
            pred pred_ = pred();
        };

        template <typename r, typename p>
        take_while_view(r&&, p) -> take_while_view<views::all_t<r>, p>;

        template <view v>
        class drop_view : public view_interface<drop_view<v>>
        {
          public:

            constexpr drop_view() = default;

            constexpr drop_view(v base, range_difference_t<v> count)
                : base_(std::move(base))
                , count_(count)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator_t<v>
            {
                auto it = ranges::begin(base_);
                (void)ranges::advance(it, count_, ranges::end(base_));
                return it;
            }

            [[nodiscard]] constexpr auto end() -> sentinel_t<v>
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const s = ranges::size(base_);
                auto const c = static_cast<decltype(s)>(count_);
                return s < c ? decltype(s)(0) : s - c;
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<v const>
            {
                auto const s = ranges::size(base_);
                auto const c = static_cast<decltype(s)>(count_);
                return s < c ? decltype(s)(0) : s - c;
            }

          private:

            v base_ = v();
            range_difference_t<v> count_ = 0;
        };

        template <typename r>
        drop_view(r&&, range_difference_t<r>) -> drop_view<views::all_t<r>>;

        template <view v, typename pred>
        class drop_while_view : public view_interface<drop_while_view<v, pred>>
        {
          public:

            constexpr drop_while_view() = default;

            constexpr drop_while_view(v base, pred p)
                : base_(std::move(base))
                , pred_(std::move(p))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator_t<v>
            {
                auto it = ranges::begin(base_);
                auto end_it = ranges::end(base_);
                while (it != end_it && invoke(pred_, *it))
                {
                    ++it;
                }
                return it;
            }

            [[nodiscard]] constexpr auto end() -> sentinel_t<v>
            {
                return ranges::end(base_);
            }

          private:

            v base_ = v();
            pred pred_ = pred();
        };

        template <typename r, typename p>
        drop_while_view(r&&, p) -> drop_while_view<views::all_t<r>, p>;

        template <view v>
            requires bidirectional_range<v>
        class reverse_view : public view_interface<reverse_view<v>>
        {
          public:

            constexpr reverse_view() = default;

            constexpr explicit reverse_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto base() const& -> v const&
            {
                return base_;
            }

            constexpr auto base() && -> v
            {
                return std::move(base_);
            }

            [[nodiscard]] constexpr auto begin()
            {
                if constexpr (common_range<v>)
                {
                    return make_reverse_iterator(ranges::end(base_));
                }
                else
                {
                    auto it = ranges::begin(base_);
                    ranges::advance(it, ranges::end(base_));
                    return make_reverse_iterator(std::move(it));
                }
            }

            [[nodiscard]] constexpr auto end()
            {
                return make_reverse_iterator(ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

            [[nodiscard]] constexpr auto size() const
                requires sized_range<v const>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        reverse_view(r&&) -> reverse_view<views::all_t<r>>;

        template <view v>
            requires (!common_range<v>) && copyable<iterator_t<v>>
        class common_view : public view_interface<common_view<v>>
        {
          public:

            constexpr common_view() = default;

            constexpr explicit common_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin()
            {
                if constexpr (random_access_range<v> && sized_range<v>)
                {
                    return ranges::begin(base_);
                }
                else
                {
                    return common_iterator<iterator_t<v>, sentinel_t<v>>(ranges::begin(base_));
                }
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (random_access_range<v> && sized_range<v>)
                {
                    return ranges::begin(base_) + static_cast<range_difference_t<v>>(ranges::size(base_));
                }
                else
                {
                    return common_iterator<iterator_t<v>, sentinel_t<v>>(ranges::end(base_));
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        common_view(r&&) -> common_view<views::all_t<r>>;

        template <view v>
        class as_rvalue_view : public view_interface<as_rvalue_view<v>>
        {
          public:

            constexpr as_rvalue_view() = default;

            constexpr explicit as_rvalue_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin()
            {
                return make_move_iterator(ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (common_range<v>)
                {
                    return make_move_iterator(ranges::end(base_));
                }
                else
                {
                    return move_sentinel<sentinel_t<v>>(ranges::end(base_));
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        as_rvalue_view(r&&) -> as_rvalue_view<views::all_t<r>>;

        template <view v>
        class as_const_view : public view_interface<as_const_view<v>>
        {
          public:

            constexpr as_const_view() = default;

            constexpr explicit as_const_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin()
            {
                return make_const_iterator(ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return make_const_sentinel(ranges::end(base_));
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        as_const_view(r&&) -> as_const_view<views::all_t<r>>;

        template <view v>
        class to_input_view : public view_interface<to_input_view<v>>
        {
          public:

            class iterator
            {
              public:

                using iterator_concept = input_iterator_tag;
                using iterator_category = input_iterator_tag;
                using value_type = range_value_t<v>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr explicit iterator(iterator_t<v> it)
                    : it_(std::move(it))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> range_reference_t<v>
                {
                    return *it_;
                }

                constexpr auto operator++() -> iterator&
                {
                    ++it_;
                    return *this;
                }

                constexpr void operator++(int)
                {
                    ++it_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.it_ == b;
                }

              private:

                iterator_t<v> it_ = iterator_t<v>();
            };

            constexpr to_input_view() = default;

            constexpr explicit to_input_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end() -> sentinel_t<v>
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        to_input_view(r&&) -> to_input_view<views::all_t<r>>;

        template <input_range v>
            requires view<v> && input_range<range_reference_t<v>>
        class join_view : public view_interface<join_view<v>>
        {
          public:

            using outer_iter = iterator_t<v>;
            using inner_rng = remove_reference_t<range_reference_t<v>>;
            using inner_iter = iterator_t<inner_rng>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = range_value_t<inner_rng>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(join_view* p, outer_iter out)
                    : parent_(p)
                    , outer_(std::move(out))
                {
                    satisfy();
                }

                [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
                {
                    return *inner_;
                }

                constexpr auto operator++() -> iterator&
                {
                    ++inner_;
                    if (inner_ == ranges::end(current_inner()))
                    {
                        ++outer_;
                        satisfy();
                    }
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    if (a.outer_ != b.outer_)
                    {
                        return false;
                    }
                    if (a.outer_ == ranges::end(a.parent_->base_))
                    {
                        return true;
                    }
                    return a.inner_ == b.inner_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.outer_ == ranges::end(a.parent_->base_);
                }

              private:

                constexpr auto current_inner() -> decltype(auto)
                {
                    if constexpr (is_lvalue_reference_v<range_reference_t<v>>)
                    {
                        return *outer_;
                    }
                    else
                    {
                        return parent_->buf_;
                    }
                }

                constexpr void satisfy()
                {
                    auto end_out = ranges::end(parent_->base_);
                    while (outer_ != end_out)
                    {
                        if constexpr (is_lvalue_reference_v<range_reference_t<v>>)
                        {
                            inner_ = ranges::begin(*outer_);
                            if (inner_ != ranges::end(*outer_))
                            {
                                return;
                            }
                        }
                        else
                        {
                            parent_->buf_ = *outer_;
                            inner_ = ranges::begin(parent_->buf_);
                            if (inner_ != ranges::end(parent_->buf_))
                            {
                                return;
                            }
                        }
                        ++outer_;
                    }
                }

                join_view* parent_ = nullptr;
                outer_iter outer_ = outer_iter();
                inner_iter inner_ = inner_iter();
            };

            constexpr join_view() = default;

            constexpr explicit join_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return default_sentinel;
            }

          private:

            v base_ = v();
            using buf_t = conditional_t<is_lvalue_reference_v<range_reference_t<v>>, int, inner_rng>;
            buf_t buf_ = buf_t();
        };

        template <typename r>
        join_view(r&&) -> join_view<views::all_t<r>>;

        template <input_range v, forward_range pattern>
            requires view<v> && view<pattern> && input_range<range_reference_t<v>>
        class join_with_view : public view_interface<join_with_view<v, pattern>>
        {
          public:

            using outer_iter = iterator_t<v>;
            using inner_rng = remove_reference_t<range_reference_t<v>>;
            using inner_iter = iterator_t<inner_rng>;
            using pat_iter = iterator_t<pattern>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = common_type_t<range_value_t<inner_rng>, range_value_t<pattern>>;
                using difference_type = ptrdiff_t;

                constexpr iterator() = default;

                constexpr iterator(join_with_view* p, outer_iter out)
                    : parent_(p)
                    , outer_(std::move(out))
                {
                    advance_to_valid();
                }

                [[nodiscard]] constexpr auto operator*() const -> value_type
                {
                    if (in_pat_)
                    {
                        return static_cast<value_type>(*pat_);
                    }
                    return static_cast<value_type>(*inner_);
                }

                constexpr auto operator++() -> iterator&
                {
                    if (in_pat_)
                    {
                        ++pat_;
                        if (pat_ == ranges::end(parent_->pattern_))
                        {
                            in_pat_ = false;
                            advance_to_valid();
                        }
                    }
                    else
                    {
                        ++inner_;
                        if (inner_ == ranges::end(*outer_))
                        {
                            ++outer_;
                            if (outer_ != ranges::end(parent_->base_))
                            {
                                pat_ = ranges::begin(parent_->pattern_);
                                if (pat_ != ranges::end(parent_->pattern_))
                                {
                                    in_pat_ = true;
                                }
                                else
                                {
                                    advance_to_valid();
                                }
                            }
                        }
                    }
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return !a.in_pat_ && a.outer_ == ranges::end(a.parent_->base_);
                }

              private:

                constexpr void advance_to_valid()
                {
                    auto end_out = ranges::end(parent_->base_);
                    while (outer_ != end_out)
                    {
                        inner_ = ranges::begin(*outer_);
                        if (inner_ != ranges::end(*outer_))
                        {
                            return;
                        }
                        ++outer_;
                        if (outer_ != end_out)
                        {
                            pat_ = ranges::begin(parent_->pattern_);
                            if (pat_ != ranges::end(parent_->pattern_))
                            {
                                in_pat_ = true;
                                return;
                            }
                        }
                    }
                }

                join_with_view* parent_ = nullptr;
                outer_iter outer_ = outer_iter();
                inner_iter inner_ = inner_iter();
                pat_iter pat_ = pat_iter();
                bool in_pat_ = false;
            };

            constexpr join_with_view() = default;

            constexpr join_with_view(v base, pattern pat)
                : base_(std::move(base))
                , pattern_(std::move(pat))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return default_sentinel;
            }

          private:

            v base_ = v();
            pattern pattern_ = pattern();
        };

        template <typename r, typename p>
        join_with_view(r&&, p&&) -> join_with_view<views::all_t<r>, views::all_t<p>>;

        template <forward_range v, forward_range pattern>
            requires view<v> && view<pattern>
        class split_view : public view_interface<split_view<v, pattern>>
        {
          public:

            using iter_t = iterator_t<v>;
            using pat_iter = iterator_t<pattern>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = subrange<iter_t>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(split_view* p, iter_t cur, bool at_end)
                    : parent_(p)
                    , cur_(std::move(cur))
                    , at_end_(at_end)
                {
                    if (!at_end_)
                    {
                        find_next();
                    }
                }

                [[nodiscard]] constexpr auto operator*() const -> value_type
                {
                    return subrange<iter_t>(cur_, next_end_);
                }

                constexpr auto operator++() -> iterator&
                {
                    if (!matched_pat_)
                    {
                        at_end_ = true;
                        cur_ = ranges::end(parent_->base_);
                        return *this;
                    }
                    cur_ = after_pat_;
                    find_next();
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.at_end_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.at_end_ == b.at_end_ && (a.at_end_ || a.cur_ == b.cur_);
                }

              private:

                constexpr void find_next()
                {
                    auto base_end = ranges::end(parent_->base_);
                    auto pat_begin = ranges::begin(parent_->pattern_);
                    auto pat_end = ranges::end(parent_->pattern_);
                    if (pat_begin == pat_end)
                    {
                        if (cur_ == base_end)
                        {
                            at_end_ = true;
                            matched_pat_ = false;
                            return;
                        }
                        next_end_ = cur_;
                        ++next_end_;
                        after_pat_ = next_end_;
                        matched_pat_ = (after_pat_ != base_end);
                        return;
                    }
                    iter_t scan = cur_;
                    while (scan != base_end)
                    {
                        iter_t s = scan;
                        pat_iter p = pat_begin;
                        while (s != base_end && p != pat_end && *s == *p)
                        {
                            ++s;
                            ++p;
                        }
                        if (p == pat_end)
                        {
                            next_end_ = scan;
                            after_pat_ = s;
                            matched_pat_ = true;
                            return;
                        }
                        ++scan;
                    }
                    next_end_ = base_end;
                    after_pat_ = base_end;
                    matched_pat_ = false;
                }

                split_view* parent_ = nullptr;
                iter_t cur_ = iter_t();
                iter_t next_end_ = iter_t();
                iter_t after_pat_ = iter_t();
                bool matched_pat_ = false;
                bool at_end_ = true;
            };

            constexpr split_view() = default;

            constexpr split_view(v base, pattern pat)
                : base_(std::move(base))
                , pattern_(std::move(pat))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_), false);
            }

            [[nodiscard]] constexpr auto end()
            {
                return default_sentinel;
            }

          private:

            v base_ = v();
            pattern pattern_ = pattern();
        };

        template <typename r, typename p>
        split_view(r&&, p&&) -> split_view<views::all_t<r>, views::all_t<p>>;

        template <forward_range v, forward_range pattern>
        using lazy_split_view = split_view<v, pattern>;

        template <input_range v, size_t n>
            requires view<v>
        class elements_view : public view_interface<elements_view<v, n>>
        {
          public:

            class iterator
            {
              public:

                using iter_t = iterator_t<v>;
                using iterator_concept = conditional_t<
                    random_access_range<v>,
                    random_access_iterator_tag,
                    conditional_t<
                        bidirectional_range<v>,
                        bidirectional_iterator_tag,
                        conditional_t<
                            forward_range<v>,
                            forward_iterator_tag,
                            input_iterator_tag
                        >
                    >
                >;
                using iterator_category = input_iterator_tag;
                using difference_type = range_difference_t<v>;
                using value_type = remove_cvref_t<decltype(std::get<n>(*declval<iter_t>()))>;

                constexpr iterator() = default;

                constexpr explicit iterator(iter_t it)
                    : current_(std::move(it))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
                {
                    return std::get<n>(*current_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++current_;
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                    requires bidirectional_range<v>
                {
                    --current_;
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                    requires bidirectional_range<v>
                {
                    iterator tmp = *this;
                    --current_;
                    return tmp;
                }

                constexpr auto operator+=(difference_type d) -> iterator&
                    requires random_access_range<v>
                {
                    current_ += d;
                    return *this;
                }

                constexpr auto operator-=(difference_type d) -> iterator&
                    requires random_access_range<v>
                {
                    current_ -= d;
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type d) const -> decltype(auto)
                    requires random_access_range<v>
                {
                    return std::get<n>(current_[d]);
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type d
                ) -> iterator
                    requires random_access_range<v>
                {
                    i += d;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type d,
                    iterator i
                ) -> iterator
                    requires random_access_range<v>
                {
                    return i + d;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type d
                ) -> iterator
                    requires random_access_range<v>
                {
                    i -= d;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) -> difference_type
                    requires sized_sentinel_for<iter_t, iter_t>
                {
                    return a.current_ - b.current_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.current_ == b.current_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.current_ == b;
                }

              private:

                iter_t current_ = iter_t();
            };

            constexpr elements_view() = default;

            constexpr explicit elements_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (common_range<v>)
                {
                    return iterator(ranges::end(base_));
                }
                else
                {
                    return ranges::end(base_);
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename v>
        using keys_view = elements_view<v, 0u>;

        template <typename v>
        using values_view = elements_view<v, 1u>;

        template <input_range... views_t>
            requires (view<views_t> && ...) && (sizeof...(views_t) > 0u)
        class zip_view : public view_interface<zip_view<views_t...>>
        {
          public:

            class iterator
            {
              public:

                using iterator_concept = conditional_t<
                    (random_access_range<views_t> && ...),
                    random_access_iterator_tag,
                    conditional_t<
                        (bidirectional_range<views_t> && ...),
                        bidirectional_iterator_tag,
                        conditional_t<
                            (forward_range<views_t> && ...),
                            forward_iterator_tag,
                            input_iterator_tag
                        >
                    >
                >;
                using iterator_category = input_iterator_tag;
                using value_type = tuple<range_value_t<views_t>...>;
                using difference_type = common_type_t<range_difference_t<views_t>...>;

                constexpr iterator() = default;

                constexpr explicit iterator(tuple<iterator_t<views_t>...> its)
                    : current_(std::move(its))
                {
                }

                [[nodiscard]] constexpr auto operator*() const
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return tuple<range_reference_t<views_t>...>(*std::get<is>(current_)...);
                    }(make_index_sequence<sizeof...(views_t)>());
                }

                constexpr auto operator++() -> iterator&
                {
                    [&]<size_t... is>(index_sequence<is...>)
                    {
                        (++std::get<is>(current_), ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                    requires (bidirectional_range<views_t> && ...)
                {
                    [&]<size_t... is>(index_sequence<is...>)
                    {
                        (--std::get<is>(current_), ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                    requires (bidirectional_range<views_t> && ...)
                {
                    iterator tmp = *this;
                    --(*this);
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) -> iterator&
                    requires (random_access_range<views_t> && ...)
                {
                    [&]<size_t... is>(index_sequence<is...>)
                    {
                        ((std::get<is>(current_) += n), ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                    return *this;
                }

                constexpr auto operator-=(difference_type n) -> iterator&
                    requires (random_access_range<views_t> && ...)
                {
                    [&]<size_t... is>(index_sequence<is...>)
                    {
                        ((std::get<is>(current_) -= n), ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type n) const
                    requires (random_access_range<views_t> && ...)
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return tuple<range_reference_t<views_t>...>(std::get<is>(current_)[n]...);
                    }(make_index_sequence<sizeof...(views_t)>());
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return ((std::get<is>(a.current_) == std::get<is>(b.current_)) || ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                }

              private:

                friend class zip_view;

                tuple<iterator_t<views_t>...> current_;
            };

            class sentinel
            {
              public:

                constexpr sentinel() = default;

                constexpr explicit sentinel(tuple<sentinel_t<views_t>...> ends)
                    : ends_(std::move(ends))
                {
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel const& b
                ) -> bool
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return ((std::get<is>(a.current_) == std::get<is>(b.ends_)) || ...);
                    }(make_index_sequence<sizeof...(views_t)>());
                }

              private:

                tuple<sentinel_t<views_t>...> ends_;
            };

            constexpr zip_view() = default;

            constexpr explicit zip_view(views_t... bases)
                : bases_(std::move(bases)...)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return [&]<size_t... is>(index_sequence<is...>)
                {
                    return iterator(tuple<iterator_t<views_t>...>(ranges::begin(std::get<is>(bases_))...));
                }(make_index_sequence<sizeof...(views_t)>());
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr ((common_range<views_t> && ...))
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return iterator(tuple<iterator_t<views_t>...>(ranges::end(std::get<is>(bases_))...));
                    }(make_index_sequence<sizeof...(views_t)>());
                }
                else
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return sentinel(tuple<sentinel_t<views_t>...>(ranges::end(std::get<is>(bases_))...));
                    }(make_index_sequence<sizeof...(views_t)>());
                }
            }

            [[nodiscard]] constexpr auto size()
                requires (sized_range<views_t> && ...)
            {
                return [&]<size_t... is>(index_sequence<is...>)
                {
                    size_t best = static_cast<size_t>(-1);
                    auto check = [&](size_t s)
                    {
                        if (s < best)
                        {
                            best = s;
                        }
                    };
                    (check(static_cast<size_t>(ranges::size(std::get<is>(bases_)))), ...);
                    return best;
                }(make_index_sequence<sizeof...(views_t)>());
            }

          private:

            tuple<views_t...> bases_;
        };

        template <typename... rs>
        zip_view(rs&&...) -> zip_view<views::all_t<rs>...>;

        template <copy_constructible f, input_range... views_t>
            requires (view<views_t> && ...) && (sizeof...(views_t) > 0u)
        class zip_transform_view : public view_interface<zip_transform_view<f, views_t...>>
        {
          public:

            using inner_t = zip_view<views_t...>;

            class iterator
            {
              public:

                using inner_iter = iterator_t<inner_t>;
                using iterator_concept = typename inner_iter::iterator_concept;
                using iterator_category = input_iterator_tag;
                using difference_type = typename inner_iter::difference_type;
                using value_type = remove_cvref_t<invoke_result_t<f&, range_reference_t<views_t>...>>;

                constexpr iterator() = default;

                constexpr iterator(zip_transform_view* p, inner_iter it)
                    : parent_(p)
                    , it_(std::move(it))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
                {
                    return std::apply(parent_->fn_, *it_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++it_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++it_;
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.it_ == b.it_;
                }

              private:

                friend class zip_transform_view;

                zip_transform_view* parent_ = nullptr;
                inner_iter it_ = inner_iter();
            };

            class sentinel
            {
              public:

                constexpr sentinel() = default;

                constexpr explicit sentinel(sentinel_t<inner_t> s)
                    : end_(std::move(s))
                {
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel const& b
                ) -> bool
                {
                    return a.it_ == b.end_;
                }

              private:

                sentinel_t<inner_t> end_ = sentinel_t<inner_t>();
            };

            constexpr zip_transform_view() = default;

            constexpr zip_transform_view(f fn, views_t... bases)
                : fn_(std::move(fn))
                , zip_(std::move(bases)...)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, zip_.begin());
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (common_range<inner_t>)
                {
                    return iterator(this, zip_.end());
                }
                else
                {
                    return sentinel(zip_.end());
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<inner_t>
            {
                return zip_.size();
            }

          private:

            f fn_ = f();
            inner_t zip_ = inner_t();
        };

        template <forward_range v, size_t n>
            requires view<v> && (n > 0u)
        class adjacent_view : public view_interface<adjacent_view<v, n>>
        {
          public:

            using iter_t = iterator_t<v>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(iter_t start, sentinel_t<v> bound)
                    : iters_()
                    , at_end_(false)
                {
                    iter_t cur = start;
                    for (size_t i = 0u; i < n; ++i)
                    {
                        if (cur == bound)
                        {
                            at_end_ = true;
                            return;
                        }
                        iters_[i] = cur;
                        ++cur;
                    }
                }

                [[nodiscard]] constexpr auto operator*() const
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return tuple<decltype(*iters_[is])...>((*iters_[is])...);
                    }(make_index_sequence<n>());
                }

                constexpr auto operator++() -> iterator&
                {
                    for (size_t i = 0u; i + 1u < n; ++i)
                    {
                        iters_[i] = iters_[i + 1u];
                    }
                    ++iters_[n - 1u];
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.at_end_ || a.iters_[n - 1u] == b;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.at_end_ == b.at_end_ && (a.at_end_ || a.iters_[0u] == b.iters_[0u]);
                }

              private:

                iter_t iters_[n];
                bool at_end_ = true;
            };

            constexpr adjacent_view() = default;

            constexpr explicit adjacent_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(ranges::begin(base_), ranges::end(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const s = static_cast<size_t>(ranges::size(base_));
                return s >= n ? (s - n + 1u) : 0u;
            }

          private:

            v base_ = v();
        };

        template <forward_range v, copy_constructible f, size_t n>
            requires view<v> && (n > 0u)
        class adjacent_transform_view : public view_interface<adjacent_transform_view<v, f, n>>
        {
          public:

            using inner_t = adjacent_view<v, n>;

            class iterator
            {
              public:

                using inner_iter = iterator_t<inner_t>;
                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(adjacent_transform_view* p, inner_iter it)
                    : parent_(p)
                    , it_(std::move(it))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> decltype(auto)
                {
                    return std::apply(parent_->fn_, *it_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++it_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++it_;
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.it_ == b;
                }

              private:

                adjacent_transform_view* parent_ = nullptr;
                inner_iter it_ = inner_iter();
            };

            constexpr adjacent_transform_view() = default;

            constexpr adjacent_transform_view(v base, f fn)
                : adj_(std::move(base))
                , fn_(std::move(fn))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, adj_.begin());
            }

            [[nodiscard]] constexpr auto end()
            {
                return adj_.end();
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return adj_.size();
            }

          private:

            inner_t adj_ = inner_t();
            f fn_ = f();
        };

        template <input_range v>
            requires view<v>
        class chunk_view : public view_interface<chunk_view<v>>
        {
          public:

            using iter_t = iterator_t<v>;
            using diff_t = range_difference_t<v>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = subrange<iter_t>;
                using difference_type = diff_t;

                constexpr iterator() = default;

                constexpr iterator(chunk_view* p, iter_t cur)
                    : parent_(p)
                    , cur_(std::move(cur))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> value_type
                {
                    iter_t end_it = cur_;
                    (void)ranges::advance(end_it, parent_->n_, ranges::end(parent_->base_));
                    return subrange<iter_t>(cur_, end_it);
                }

                constexpr auto operator++() -> iterator&
                {
                    (void)ranges::advance(cur_, parent_->n_, ranges::end(parent_->base_));
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.cur_ == b;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.cur_ == b.cur_;
                }

              private:

                chunk_view* parent_ = nullptr;
                iter_t cur_ = iter_t();
            };

            constexpr chunk_view() = default;

            constexpr chunk_view(v base, diff_t n)
                : base_(std::move(base))
                , n_(n)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const s = static_cast<size_t>(ranges::size(base_));
                auto const step = static_cast<size_t>(n_);
                return (s + step - 1u) / step;
            }

          private:

            v base_ = v();
            diff_t n_ = 1;
        };

        template <forward_range v, indirect_binary_predicate<iterator_t<v>, iterator_t<v>> pred>
            requires view<v>
        class chunk_by_view : public view_interface<chunk_by_view<v, pred>>
        {
          public:

            using iter_t = iterator_t<v>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = subrange<iter_t>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(chunk_by_view* p, iter_t cur)
                    : parent_(p)
                    , cur_(std::move(cur))
                {
                    find_next();
                }

                [[nodiscard]] constexpr auto operator*() const -> value_type
                {
                    return subrange<iter_t>(cur_, next_);
                }

                constexpr auto operator++() -> iterator&
                {
                    cur_ = next_;
                    find_next();
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.cur_ == ranges::end(a.parent_->base_);
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.cur_ == b.cur_;
                }

              private:

                constexpr void find_next()
                {
                    auto end_it = ranges::end(parent_->base_);
                    if (cur_ == end_it)
                    {
                        next_ = cur_;
                        return;
                    }
                    iter_t prev_it = cur_;
                    next_ = cur_;
                    ++next_;
                    while (next_ != end_it && invoke(parent_->pred_, *prev_it, *next_))
                    {
                        prev_it = next_;
                        ++next_;
                    }
                }

                chunk_by_view* parent_ = nullptr;
                iter_t cur_ = iter_t();
                iter_t next_ = iter_t();
            };

            constexpr chunk_by_view() = default;

            constexpr chunk_by_view(v base, pred p)
                : base_(std::move(base))
                , pred_(std::move(p))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return default_sentinel;
            }

          private:

            v base_ = v();
            pred pred_ = pred();
        };

        template <forward_range v>
            requires view<v>
        class slide_view : public view_interface<slide_view<v>>
        {
          public:

            using iter_t = iterator_t<v>;
            using diff_t = range_difference_t<v>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = subrange<iter_t>;
                using difference_type = diff_t;

                constexpr iterator() = default;

                constexpr iterator(iter_t first, sentinel_t<v> bound, diff_t n)
                    : first_(std::move(first))
                    , last_(first_)
                {
                    diff_t const rem = ranges::advance(last_, n, bound);
                    at_end_ = (rem != 0);
                }

                [[nodiscard]] constexpr auto operator*() const -> value_type
                {
                    return subrange<iter_t>(first_, last_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++first_;
                    ++last_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.at_end_ || a.last_ == b;
                }

              private:

                iter_t first_ = iter_t();
                iter_t last_ = iter_t();
                bool at_end_ = true;
            };

            constexpr slide_view() = default;

            constexpr slide_view(v base, diff_t n)
                : base_(std::move(base))
                , n_(n)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(ranges::begin(base_), ranges::end(base_), n_);
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const s = static_cast<diff_t>(ranges::size(base_));
                return s >= n_ ? static_cast<size_t>(s - n_ + 1) : 0u;
            }

          private:

            v base_ = v();
            diff_t n_ = 1;
        };

        template <input_range v>
            requires view<v>
        class stride_view : public view_interface<stride_view<v>>
        {
          public:

            using iter_t = iterator_t<v>;
            using diff_t = range_difference_t<v>;

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = range_value_t<v>;
                using difference_type = diff_t;

                constexpr iterator() = default;

                constexpr iterator(stride_view* p, iter_t cur)
                    : parent_(p)
                    , cur_(std::move(cur))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> range_reference_t<v>
                {
                    return *cur_;
                }

                constexpr auto operator++() -> iterator&
                {
                    (void)ranges::advance(cur_, parent_->stride_, ranges::end(parent_->base_));
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.cur_ == b;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.cur_ == b.cur_;
                }

              private:

                stride_view* parent_ = nullptr;
                iter_t cur_ = iter_t();
            };

            constexpr stride_view() = default;

            constexpr stride_view(v base, diff_t stride)
                : base_(std::move(base))
                , stride_(stride)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                auto const s = static_cast<size_t>(ranges::size(base_));
                auto const st = static_cast<size_t>(stride_);
                return (s + st - 1u) / st;
            }

          private:

            v base_ = v();
            diff_t stride_ = 1;
        };

        template <input_range v>
            requires view<v>
        class enumerate_view : public view_interface<enumerate_view<v>>
        {
          public:

            using iter_t = iterator_t<v>;
            using diff_t = range_difference_t<v>;

            class iterator
            {
              public:

                using iterator_concept = conditional_t<
                    random_access_range<v>,
                    random_access_iterator_tag,
                    conditional_t<
                        bidirectional_range<v>,
                        bidirectional_iterator_tag,
                        conditional_t<
                            forward_range<v>,
                            forward_iterator_tag,
                            input_iterator_tag
                        >
                    >
                >;
                using iterator_category = input_iterator_tag;
                using difference_type = diff_t;
                using value_type = tuple<diff_t, range_value_t<v>>;

                constexpr iterator() = default;

                constexpr iterator(iter_t it, diff_t idx)
                    : current_(std::move(it))
                    , pos_(idx)
                {
                }

                [[nodiscard]] constexpr auto operator*() const
                {
                    return tuple<diff_t, range_reference_t<v>>(pos_, *current_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    ++pos_;
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                constexpr auto operator--() -> iterator&
                    requires bidirectional_range<v>
                {
                    --current_;
                    --pos_;
                    return *this;
                }

                constexpr auto operator--(int) -> iterator
                    requires bidirectional_range<v>
                {
                    iterator tmp = *this;
                    --(*this);
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) -> iterator&
                    requires random_access_range<v>
                {
                    current_ += n;
                    pos_ += n;
                    return *this;
                }

                constexpr auto operator-=(difference_type n) -> iterator&
                    requires random_access_range<v>
                {
                    current_ -= n;
                    pos_ -= n;
                    return *this;
                }

                [[nodiscard]] constexpr auto operator[](difference_type n) const
                    requires random_access_range<v>
                {
                    return tuple<diff_t, range_reference_t<v>>(pos_ + n, current_[n]);
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires random_access_range<v>
                {
                    i += n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type n,
                    iterator i
                ) -> iterator
                    requires random_access_range<v>
                {
                    return i + n;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires random_access_range<v>
                {
                    i -= n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) -> difference_type
                {
                    return a.pos_ - b.pos_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.pos_ == b.pos_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.current_ == b;
                }

              private:

                iter_t current_ = iter_t();
                diff_t pos_ = 0;
            };

            constexpr enumerate_view() = default;

            constexpr explicit enumerate_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(ranges::begin(base_), 0);
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
        };

        template <typename r>
        enumerate_view(r&&) -> enumerate_view<views::all_t<r>>;

        template <input_range v0, forward_range... vs>
            requires view<v0> && (view<vs> && ...)
        class cartesian_product_view : public view_interface<cartesian_product_view<v0, vs...>>
        {
          public:

            class iterator
            {
              public:

                using iterator_concept = forward_iterator_tag;
                using iterator_category = forward_iterator_tag;
                using value_type = tuple<range_value_t<v0>, range_value_t<vs>...>;
                using difference_type = ptrdiff_t;

                constexpr iterator() = default;

                constexpr iterator(
                    cartesian_product_view* p,
                    tuple<iterator_t<v0>, iterator_t<vs>...> its,
                    bool at_end
                )
                    : parent_(p)
                    , current_(std::move(its))
                    , at_end_(at_end)
                {
                }

                [[nodiscard]] constexpr auto operator*() const
                {
                    return [&]<size_t... is>(index_sequence<is...>)
                    {
                        return tuple<range_reference_t<v0>, range_reference_t<vs>...>(
                            *std::get<is>(current_)...
                        );
                    }(make_index_sequence<1u + sizeof...(vs)>());
                }

                constexpr auto operator++() -> iterator&
                {
                    advance_dim<sizeof...(vs)>();
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.at_end_;
                }

              private:

                template <size_t d>
                constexpr void advance_dim()
                {
                    auto& it = std::get<d>(current_);
                    ++it;
                    if constexpr (d == 0u)
                    {
                        if (it == ranges::end(std::get<0u>(parent_->bases_)))
                        {
                            at_end_ = true;
                        }
                    }
                    else
                    {
                        if (it == ranges::end(std::get<d>(parent_->bases_)))
                        {
                            it = ranges::begin(std::get<d>(parent_->bases_));
                            advance_dim<d - 1u>();
                        }
                    }
                }

                cartesian_product_view* parent_ = nullptr;
                tuple<iterator_t<v0>, iterator_t<vs>...> current_;
                bool at_end_ = true;
            };

            constexpr cartesian_product_view() = default;

            constexpr explicit cartesian_product_view(v0 b0, vs... rest)
                : bases_(std::move(b0), std::move(rest)...)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                bool any_empty = false;
                [&]<size_t... is>(index_sequence<is...>)
                {
                    auto chk = [&](auto& r)
                    {
                        if (ranges::begin(r) == ranges::end(r))
                        {
                            any_empty = true;
                        }
                    };
                    (chk(std::get<is>(bases_)), ...);
                }(make_index_sequence<1u + sizeof...(vs)>());

                return [&]<size_t... is>(index_sequence<is...>)
                {
                    return iterator(
                        this,
                        tuple<iterator_t<v0>, iterator_t<vs>...>(ranges::begin(std::get<is>(bases_))...),
                        any_empty
                    );
                }(make_index_sequence<1u + sizeof...(vs)>());
            }

            [[nodiscard]] constexpr auto end()
            {
                return default_sentinel;
            }

          private:

            tuple<v0, vs...> bases_;
        };

        template <typename... rs>
        cartesian_product_view(rs&&...) -> cartesian_product_view<views::all_t<rs>...>;

        template <input_range... vs>
            requires (view<vs> && ...) && (sizeof...(vs) > 0u)
        class concat_view : public view_interface<concat_view<vs...>>
        {
          public:

            using ref_t = common_reference_t<range_reference_t<vs>...>;
            using val_t = common_type_t<range_value_t<vs>...>;
            using diff_t = common_type_t<range_difference_t<vs>...>;

            class iterator
            {
              public:

                using iterator_concept = conditional_t<
                    (random_access_range<vs> && ...) && (sized_range<vs> && ...),
                    random_access_iterator_tag,
                    forward_iterator_tag
                >;
                using iterator_category = iterator_concept;
                using value_type = val_t;
                using difference_type = diff_t;

                constexpr iterator() = default;

                constexpr iterator(concat_view* p, size_t seg, diff_t pos)
                    : parent_(p)
                    , seg_(seg)
                    , pos_(pos)
                {
                    skip_empty();
                }

                [[nodiscard]] constexpr auto operator*() const -> ref_t
                {
                    return get_elem(seg_, pos_);
                }

                constexpr auto operator++() -> iterator&
                {
                    ++pos_;
                    skip_empty();
                    return *this;
                }

                constexpr auto operator++(int) -> iterator
                {
                    iterator tmp = *this;
                    ++(*this);
                    return tmp;
                }

                constexpr auto operator+=(difference_type n) -> iterator&
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    diff_t total = global_index() + n;
                    locate_global(total);
                    return *this;
                }

                constexpr auto operator-=(difference_type n) -> iterator&
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    return *this += (-n);
                }

                [[nodiscard]] constexpr auto operator[](difference_type n) const -> ref_t
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    iterator tmp = *this;
                    tmp += n;
                    return *tmp;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    i += n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator+(
                    difference_type n,
                    iterator i
                ) -> iterator
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    return i + n;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator i,
                    difference_type n
                ) -> iterator
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    i -= n;
                    return i;
                }

                [[nodiscard]] friend constexpr auto operator-(
                    iterator const& a,
                    iterator const& b
                ) -> difference_type
                    requires (random_access_range<vs> && ...) && (sized_range<vs> && ...)
                {
                    return a.global_index() - b.global_index();
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    iterator const& b
                ) -> bool
                {
                    return a.seg_ == b.seg_ && a.pos_ == b.pos_;
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.seg_ >= sizeof...(vs);
                }

              private:

                constexpr auto seg_size(size_t idx) const -> diff_t
                {
                    diff_t out = 0;
                    size_t i = 0u;
                    [&]<size_t... is>(index_sequence<is...>)
                    {
                        auto pick = [&](auto& r)
                        {
                            if (i == idx)
                            {
                                out = static_cast<diff_t>(ranges::size(r));
                            }
                            ++i;
                        };
                        (pick(std::get<is>(parent_->bases_)), ...);
                    }(make_index_sequence<sizeof...(vs)>());
                    return out;
                }

                constexpr auto get_elem(size_t idx, diff_t off) const -> ref_t
                {
                    if constexpr (sizeof...(vs) == 1u)
                    {
                        return static_cast<ref_t>(ranges::begin(std::get<0u>(parent_->bases_))[off]);
                    }
                    else
                    {
                        return get_elem_impl<0u>(idx, off);
                    }
                }

                template <size_t i>
                constexpr auto get_elem_impl(size_t idx, diff_t off) const -> ref_t
                {
                    if (i == idx)
                    {
                        auto it = ranges::begin(std::get<i>(parent_->bases_));
                        ranges::advance(it, off);
                        return static_cast<ref_t>(*it);
                    }
                    if constexpr (i + 1u < sizeof...(vs))
                    {
                        return get_elem_impl<i + 1u>(idx, off);
                    }
                    unreachable();
                }

                constexpr void skip_empty()
                {
                    while (seg_ < sizeof...(vs) && pos_ >= seg_size(seg_))
                    {
                        pos_ = 0;
                        ++seg_;
                    }
                }

                constexpr auto global_index() const -> diff_t
                {
                    diff_t acc = pos_;
                    for (size_t i = 0u; i < seg_ && i < sizeof...(vs); ++i)
                    {
                        acc += seg_size(i);
                    }
                    return acc;
                }

                constexpr void locate_global(diff_t total)
                {
                    seg_ = 0u;
                    pos_ = total;
                    while (seg_ < sizeof...(vs))
                    {
                        diff_t const s = seg_size(seg_);
                        if (pos_ < s)
                        {
                            return;
                        }
                        pos_ -= s;
                        ++seg_;
                    }
                    pos_ = 0;
                }

                concat_view* parent_ = nullptr;
                size_t seg_ = sizeof...(vs);
                diff_t pos_ = 0;
            };

            constexpr concat_view() = default;

            constexpr explicit concat_view(vs... bases)
                : bases_(std::move(bases)...)
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                return iterator(this, 0u, 0);
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr ((random_access_range<vs> && ...) && (sized_range<vs> && ...))
                {
                    return iterator(this, sizeof...(vs), 0);
                }
                else
                {
                    return default_sentinel;
                }
            }

            [[nodiscard]] constexpr auto size()
                requires (sized_range<vs> && ...)
            {
                return [&]<size_t... is>(index_sequence<is...>)
                {
                    return (static_cast<size_t>(ranges::size(std::get<is>(bases_))) + ...);
                }(make_index_sequence<sizeof...(vs)>());
            }

          private:

            tuple<vs...> bases_;
        };

        template <typename... rs>
        concat_view(rs&&...) -> concat_view<views::all_t<rs>...>;

        template <input_range v>
            requires view<v>
        class cache_latest_view : public view_interface<cache_latest_view<v>>
        {
          public:

            using ref_t = range_reference_t<v>;
            using cached_t = conditional_t<
                is_lvalue_reference_v<ref_t>,
                remove_reference_t<ref_t>*,
                range_value_t<v>
            >;

            class iterator
            {
              public:

                using iterator_concept = input_iterator_tag;
                using iterator_category = input_iterator_tag;
                using value_type = range_value_t<v>;
                using difference_type = range_difference_t<v>;

                constexpr iterator() = default;

                constexpr iterator(cache_latest_view* p, iterator_t<v> it)
                    : parent_(p)
                    , current_(std::move(it))
                {
                }

                [[nodiscard]] constexpr auto operator*() const -> ref_t
                {
                    if (!parent_->cached_.has_value())
                    {
                        if constexpr (is_lvalue_reference_v<ref_t>)
                        {
                            parent_->cached_.emplace(addressof(*current_));
                        }
                        else
                        {
                            parent_->cached_.emplace(*current_);
                        }
                    }
                    if constexpr (is_lvalue_reference_v<ref_t>)
                    {
                        return **parent_->cached_;
                    }
                    else
                    {
                        return *parent_->cached_;
                    }
                }

                constexpr auto operator++() -> iterator&
                {
                    ++current_;
                    parent_->cached_.reset();
                    return *this;
                }

                constexpr void operator++(int)
                {
                    ++(*this);
                }

                [[nodiscard]] friend constexpr auto operator==(
                    iterator const& a,
                    sentinel_t<v> const& b
                ) -> bool
                {
                    return a.current_ == b;
                }

              private:

                cache_latest_view* parent_ = nullptr;
                iterator_t<v> current_ = iterator_t<v>();
            };

            constexpr cache_latest_view() = default;

            constexpr explicit cache_latest_view(v base)
                : base_(std::move(base))
            {
            }

            [[nodiscard]] constexpr auto begin() -> iterator
            {
                cached_.reset();
                return iterator(this, ranges::begin(base_));
            }

            [[nodiscard]] constexpr auto end()
            {
                return ranges::end(base_);
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                return ranges::size(base_);
            }

          private:

            v base_ = v();
            mutable optional<cached_t> cached_;
        };

        template <typename r>
        cache_latest_view(r&&) -> cache_latest_view<views::all_t<r>>;

        template <view v>
        class slice_view : public view_interface<slice_view<v>>
        {
          public:

            using diff_t = range_difference_t<v>;

            constexpr slice_view() = default;

            constexpr slice_view(v base, diff_t lo, diff_t hi)
                : base_(std::move(base))
                , lo_(lo)
                , hi_(hi)
            {
            }

            [[nodiscard]] constexpr auto begin()
            {
                auto it = ranges::begin(base_);
                (void)ranges::advance(it, lo_, ranges::end(base_));
                return it;
            }

            [[nodiscard]] constexpr auto end()
            {
                if constexpr (random_access_range<v> && sized_range<v>)
                {
                    diff_t const s = static_cast<diff_t>(ranges::size(base_));
                    diff_t const clamped_hi = hi_ < s ? hi_ : s;
                    diff_t const clamped_lo = lo_ < clamped_hi ? lo_ : clamped_hi;
                    return ranges::begin(base_) + clamped_hi + (clamped_lo - clamped_lo);
                }
                else
                {
                    auto it = ranges::begin(base_);
                    (void)ranges::advance(it, hi_, ranges::end(base_));
                    return it;
                }
            }

            [[nodiscard]] constexpr auto size()
                requires sized_range<v>
            {
                diff_t const s = static_cast<diff_t>(ranges::size(base_));
                diff_t const clamped_hi = hi_ < s ? hi_ : s;
                return clamped_hi > lo_ ? static_cast<size_t>(clamped_hi - lo_) : 0u;
            }

          private:

            v base_ = v();
            diff_t lo_ = 0;
            diff_t hi_ = 0;
        };

        enum class any_view_options : unsigned int
        {
            input = 1u,
            forward = 2u,
            bidirectional = 4u,
            random_access = 8u,
            sized = 16u,
            borrowed = 32u
        };

        template <
            typename ref,
            any_view_options opts = any_view_options::input,
            typename val = remove_cvref_t<ref>,
            typename diff = ptrdiff_t
        >
        class any_view : public view_interface<any_view<ref, opts, val, diff>>
        {
          private:

            struct iter_vtable
            {
                ref (*deref)(void*) = nullptr;
                void (*inc)(void*) = nullptr;
                bool (*at_end)(void const*) = nullptr;
                void* (*clone)(void const*) = nullptr;
                void (*destroy)(void*) = nullptr;
            };

          public:

            class iterator
            {
              public:

                using iterator_concept = input_iterator_tag;
                using iterator_category = input_iterator_tag;
                using value_type = val;
                using difference_type = diff;

                constexpr iterator() noexcept = default;

                iterator(void* state, iter_vtable const* vt) noexcept
                    : state_(state)
                    , vt_(vt)
                {
                }

                iterator(iterator&& other) noexcept
                    : state_(other.state_)
                    , vt_(other.vt_)
                {
                    other.state_ = nullptr;
                    other.vt_ = nullptr;
                }

                iterator(iterator const& other)
                    : state_(other.vt_ != nullptr ? other.vt_->clone(other.state_) : nullptr)
                    , vt_(other.vt_)
                {
                }

                auto operator=(iterator&& other) noexcept -> iterator&
                {
                    if (this != &other)
                    {
                        reset();
                        state_ = other.state_;
                        vt_ = other.vt_;
                        other.state_ = nullptr;
                        other.vt_ = nullptr;
                    }
                    return *this;
                }

                auto operator=(iterator const& other) -> iterator&
                {
                    if (this != &other)
                    {
                        reset();
                        vt_ = other.vt_;
                        state_ = vt_ != nullptr ? vt_->clone(other.state_) : nullptr;
                    }
                    return *this;
                }

                ~iterator()
                {
                    reset();
                }

                [[nodiscard]] auto operator*() const -> ref
                {
                    return vt_->deref(state_);
                }

                auto operator++() -> iterator&
                {
                    vt_->inc(state_);
                    return *this;
                }

                void operator++(int)
                {
                    vt_->inc(state_);
                }

                [[nodiscard]] friend auto operator==(
                    iterator const& a,
                    default_sentinel_t
                ) -> bool
                {
                    return a.vt_ == nullptr || a.vt_->at_end(a.state_);
                }

              private:

                void reset() noexcept
                {
                    if (state_ != nullptr && vt_ != nullptr)
                    {
                        vt_->destroy(state_);
                    }
                    state_ = nullptr;
                    vt_ = nullptr;
                }

                void* state_ = nullptr;
                iter_vtable const* vt_ = nullptr;
            };

            any_view() noexcept = default;

            template <viewable_range r>
                requires (!same_as<remove_cvref_t<r>, any_view>)
            any_view(r&& rng)
            {
                using view_t = views::all_t<r>;
                struct model
                {
                    view_t v;
                };
                model* m = new model
                {
                    views::all(forward<r>(rng))
                };
                holder_ = m;
                destroy_holder_ = [](void* p)
                {
                    delete static_cast<model*>(p);
                };
                make_begin_ = [](void* p) -> iterator
                {
                    auto* md = static_cast<model*>(p);
                    struct iter_state
                    {
                        iterator_t<view_t> cur;
                        sentinel_t<view_t> end;
                    };
                    static constexpr iter_vtable vt =
                    {
                        [](void* s) -> ref
                        {
                            return static_cast<ref>(*static_cast<iter_state*>(s)->cur);
                        },
                        [](void* s)
                        {
                            ++static_cast<iter_state*>(s)->cur;
                        },
                        [](void const* s) -> bool
                        {
                            auto const* st = static_cast<iter_state const*>(s);
                            return st->cur == st->end;
                        },
                        [](void const* s) -> void*
                        {
                            auto const* st = static_cast<iter_state const*>(s);
                            return new iter_state(*st);
                        },
                        [](void* s)
                        {
                            delete static_cast<iter_state*>(s);
                        }
                    };
                    return iterator(
                        new iter_state
                        {
                            ranges::begin(md->v),
                            ranges::end(md->v)
                        },
                        &vt
                    );
                };
            }

            any_view(any_view&& other) noexcept
                : holder_(other.holder_)
                , make_begin_(other.make_begin_)
                , destroy_holder_(other.destroy_holder_)
            {
                other.holder_ = nullptr;
                other.make_begin_ = nullptr;
                other.destroy_holder_ = nullptr;
            }

            auto operator=(any_view&& other) noexcept -> any_view&
            {
                if (this != &other)
                {
                    if (holder_ != nullptr && destroy_holder_ != nullptr)
                    {
                        destroy_holder_(holder_);
                    }
                    holder_ = other.holder_;
                    make_begin_ = other.make_begin_;
                    destroy_holder_ = other.destroy_holder_;
                    other.holder_ = nullptr;
                    other.make_begin_ = nullptr;
                    other.destroy_holder_ = nullptr;
                }
                return *this;
            }

            ~any_view()
            {
                if (holder_ != nullptr && destroy_holder_ != nullptr)
                {
                    destroy_holder_(holder_);
                }
            }

            [[nodiscard]] auto begin() -> iterator
            {
                return make_begin_ != nullptr ? make_begin_(holder_) : iterator();
            }

            [[nodiscard]] auto end() const noexcept -> default_sentinel_t
            {
                return default_sentinel;
            }

          private:

            void* holder_ = nullptr;
            iterator (*make_begin_)(void*) = nullptr;
            void (*destroy_holder_)(void*) = nullptr;
        };

        namespace views_detail
        {
            struct single_fn
            {
                template <typename t>
                constexpr auto operator()(t&& val) const
                {
                    return single_view<decay_t<t>>(forward<t>(val));
                }
            };

            struct iota_fn
            {
                template <weakly_incrementable w>
                constexpr auto operator()(w val) const
                {
                    return iota_view<w>(std::move(val));
                }

                template <weakly_incrementable w, semiregular b>
                constexpr auto operator()(w val, b bound) const
                {
                    return iota_view<w, b>(std::move(val), std::move(bound));
                }
            };

            struct indices_fn
            {
                template <integral t>
                constexpr auto operator()(t bound) const
                {
                    return iota_view<t, t>(t(0), bound);
                }
            };

            struct repeat_fn
            {
                template <typename t>
                constexpr auto operator()(t&& val) const
                {
                    return repeat_view<decay_t<t>>(forward<t>(val));
                }

                template <typename t, semiregular b>
                constexpr auto operator()(t&& val, b bound) const
                {
                    return repeat_view<decay_t<t>, b>(forward<t>(val), std::move(bound));
                }
            };

            struct counted_fn
            {
                template <input_or_output_iterator it>
                constexpr auto operator()(it i, iter_difference_t<it> n) const
                {
                    if constexpr (contiguous_iterator<it>)
                    {
                        return span<remove_reference_t<iter_reference_t<it>>>(
                            to_address(i),
                            static_cast<size_t>(n)
                        );
                    }
                    else
                    {
                        return subrange<counted_iterator<it>, default_sentinel_t>(
                            counted_iterator<it>(std::move(i), n),
                            default_sentinel
                        );
                    }
                }
            };

            template <typename fn_t>
            struct transform_closure : range_adaptor_closure<transform_closure<fn_t>>
            {
                fn_t fn_;

                constexpr explicit transform_closure(fn_t fn)
                    : fn_(std::move(fn))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return transform_view(forward<r>(rng), fn_);
                }
            };

            struct transform_fn
            {
                template <viewable_range r, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t fn) const
                {
                    return transform_view(forward<r>(rng), std::move(fn));
                }

                template <typename fn_t>
                constexpr auto operator()(fn_t fn) const
                {
                    return transform_closure<fn_t>(std::move(fn));
                }
            };

            template <typename pred_t>
            struct filter_closure : range_adaptor_closure<filter_closure<pred_t>>
            {
                pred_t pred_;

                constexpr explicit filter_closure(pred_t p)
                    : pred_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return filter_view(forward<r>(rng), pred_);
                }
            };

            struct filter_fn
            {
                template <viewable_range r, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t p) const
                {
                    return filter_view(forward<r>(rng), std::move(p));
                }

                template <typename pred_t>
                constexpr auto operator()(pred_t p) const
                {
                    return filter_closure<pred_t>(std::move(p));
                }
            };

            template <typename diff_t>
            struct take_closure : range_adaptor_closure<take_closure<diff_t>>
            {
                diff_t n_;

                constexpr explicit take_closure(diff_t n)
                    : n_(n)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return take_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(n_)
                    );
                }
            };

            struct take_fn
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                {
                    return take_view<views::all_t<r>>(views::all(forward<r>(rng)), n);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t n) const
                {
                    return take_closure<diff_t>(n);
                }
            };

            template <typename pred_t>
            struct take_while_closure : range_adaptor_closure<take_while_closure<pred_t>>
            {
                pred_t pred_;

                constexpr explicit take_while_closure(pred_t p)
                    : pred_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return take_while_view(forward<r>(rng), pred_);
                }
            };

            struct take_while_fn
            {
                template <viewable_range r, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t p) const
                {
                    return take_while_view(forward<r>(rng), std::move(p));
                }

                template <typename pred_t>
                constexpr auto operator()(pred_t p) const
                {
                    return take_while_closure<pred_t>(std::move(p));
                }
            };

            template <typename diff_t>
            struct drop_closure : range_adaptor_closure<drop_closure<diff_t>>
            {
                diff_t n_;

                constexpr explicit drop_closure(diff_t n)
                    : n_(n)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return drop_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(n_)
                    );
                }
            };

            struct drop_fn
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                {
                    return drop_view<views::all_t<r>>(views::all(forward<r>(rng)), n);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t n) const
                {
                    return drop_closure<diff_t>(n);
                }
            };

            template <typename pred_t>
            struct drop_while_closure : range_adaptor_closure<drop_while_closure<pred_t>>
            {
                pred_t pred_;

                constexpr explicit drop_while_closure(pred_t p)
                    : pred_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return drop_while_view(forward<r>(rng), pred_);
                }
            };

            struct drop_while_fn
            {
                template <viewable_range r, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t p) const
                {
                    return drop_while_view(forward<r>(rng), std::move(p));
                }

                template <typename pred_t>
                constexpr auto operator()(pred_t p) const
                {
                    return drop_while_closure<pred_t>(std::move(p));
                }
            };

            template <typename diff_t>
            struct slice_closure : range_adaptor_closure<slice_closure<diff_t>>
            {
                diff_t lo_;
                diff_t hi_;

                constexpr slice_closure(diff_t lo, diff_t hi)
                    : lo_(lo)
                    , hi_(hi)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return slice_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(lo_),
                        static_cast<range_difference_t<r>>(hi_)
                    );
                }
            };

            struct slice_fn
            {
                template <viewable_range r>
                constexpr auto operator()(
                    r&& rng,
                    range_difference_t<r> lo,
                    range_difference_t<r> hi
                ) const
                {
                    return slice_view<views::all_t<r>>(views::all(forward<r>(rng)), lo, hi);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t lo, diff_t hi) const
                {
                    return slice_closure<diff_t>(lo, hi);
                }
            };

            struct reverse_fn : range_adaptor_closure<reverse_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return reverse_view(forward<r>(rng));
                }
            };

            struct common_fn : range_adaptor_closure<common_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    if constexpr (common_range<r>)
                    {
                        return views::all(forward<r>(rng));
                    }
                    else
                    {
                        return common_view(forward<r>(rng));
                    }
                }
            };

            struct as_rvalue_fn : range_adaptor_closure<as_rvalue_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return as_rvalue_view(forward<r>(rng));
                }
            };

            struct as_const_fn : range_adaptor_closure<as_const_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return as_const_view(forward<r>(rng));
                }
            };

            struct to_input_fn : range_adaptor_closure<to_input_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return to_input_view(forward<r>(rng));
                }
            };

            struct join_fn : range_adaptor_closure<join_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return join_view(forward<r>(rng));
                }
            };

            template <typename pat_t>
            struct join_with_closure : range_adaptor_closure<join_with_closure<pat_t>>
            {
                pat_t pat_;

                constexpr explicit join_with_closure(pat_t p)
                    : pat_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    if constexpr (viewable_range<pat_t>)
                    {
                        return join_with_view(forward<r>(rng), pat_);
                    }
                    else
                    {
                        return join_with_view(forward<r>(rng), single_view<pat_t>(pat_));
                    }
                }
            };

            struct join_with_fn
            {
                template <viewable_range r, typename pat_t>
                constexpr auto operator()(r&& rng, pat_t&& p) const
                {
                    if constexpr (viewable_range<pat_t>)
                    {
                        return join_with_view(forward<r>(rng), forward<pat_t>(p));
                    }
                    else
                    {
                        return join_with_view(
                            forward<r>(rng),
                            single_view<decay_t<pat_t>>(forward<pat_t>(p))
                        );
                    }
                }

                template <typename pat_t>
                constexpr auto operator()(pat_t&& p) const
                {
                    return join_with_closure<decay_t<pat_t>>(forward<pat_t>(p));
                }
            };

            template <typename pat_t>
            struct split_closure : range_adaptor_closure<split_closure<pat_t>>
            {
                pat_t pat_;

                constexpr explicit split_closure(pat_t p)
                    : pat_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    if constexpr (viewable_range<pat_t>)
                    {
                        return split_view(forward<r>(rng), pat_);
                    }
                    else
                    {
                        return split_view(forward<r>(rng), single_view<pat_t>(pat_));
                    }
                }
            };

            struct split_fn
            {
                template <viewable_range r, typename pat_t>
                constexpr auto operator()(r&& rng, pat_t&& p) const
                {
                    if constexpr (viewable_range<pat_t>)
                    {
                        return split_view(forward<r>(rng), forward<pat_t>(p));
                    }
                    else
                    {
                        return split_view(
                            forward<r>(rng),
                            single_view<decay_t<pat_t>>(forward<pat_t>(p))
                        );
                    }
                }

                template <typename pat_t>
                constexpr auto operator()(pat_t&& p) const
                {
                    return split_closure<decay_t<pat_t>>(forward<pat_t>(p));
                }
            };

            template <size_t n>
            struct elements_fn : range_adaptor_closure<elements_fn<n>>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return elements_view<views::all_t<r>, n>(views::all(forward<r>(rng)));
                }
            };

            struct zip_fn
            {
                template <viewable_range... rs>
                constexpr auto operator()(rs&&... rngs) const
                {
                    return zip_view<views::all_t<rs>...>(views::all(forward<rs>(rngs))...);
                }
            };

            struct zip_transform_fn
            {
                template <typename fn_t, viewable_range... rs>
                constexpr auto operator()(fn_t fn, rs&&... rngs) const
                {
                    return zip_transform_view<fn_t, views::all_t<rs>...>(
                        std::move(fn),
                        views::all(forward<rs>(rngs))...
                    );
                }
            };

            template <size_t n>
            struct adjacent_fn : range_adaptor_closure<adjacent_fn<n>>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return adjacent_view<views::all_t<r>, n>(views::all(forward<r>(rng)));
                }
            };

            template <size_t n, typename fn_t>
            struct adjacent_transform_closure
                : range_adaptor_closure<adjacent_transform_closure<n, fn_t>>
            {
                fn_t fn_;

                constexpr explicit adjacent_transform_closure(fn_t fn)
                    : fn_(std::move(fn))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return adjacent_transform_view<views::all_t<r>, fn_t, n>(
                        views::all(forward<r>(rng)),
                        fn_
                    );
                }
            };

            template <size_t n>
            struct adjacent_transform_fn
            {
                template <viewable_range r, typename fn_t>
                constexpr auto operator()(r&& rng, fn_t fn) const
                {
                    return adjacent_transform_view<views::all_t<r>, fn_t, n>(
                        views::all(forward<r>(rng)),
                        std::move(fn)
                    );
                }

                template <typename fn_t>
                constexpr auto operator()(fn_t fn) const
                {
                    return adjacent_transform_closure<n, fn_t>(std::move(fn));
                }
            };

            template <typename diff_t>
            struct chunk_closure : range_adaptor_closure<chunk_closure<diff_t>>
            {
                diff_t n_;

                constexpr explicit chunk_closure(diff_t n)
                    : n_(n)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return chunk_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(n_)
                    );
                }
            };

            struct chunk_fn
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                {
                    return chunk_view<views::all_t<r>>(views::all(forward<r>(rng)), n);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t n) const
                {
                    return chunk_closure<diff_t>(n);
                }
            };

            template <typename pred_t>
            struct chunk_by_closure : range_adaptor_closure<chunk_by_closure<pred_t>>
            {
                pred_t pred_;

                constexpr explicit chunk_by_closure(pred_t p)
                    : pred_(std::move(p))
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return chunk_by_view<views::all_t<r>, pred_t>(
                        views::all(forward<r>(rng)),
                        pred_
                    );
                }
            };

            struct chunk_by_fn
            {
                template <viewable_range r, typename pred_t>
                constexpr auto operator()(r&& rng, pred_t p) const
                {
                    return chunk_by_view<views::all_t<r>, pred_t>(
                        views::all(forward<r>(rng)),
                        std::move(p)
                    );
                }

                template <typename pred_t>
                constexpr auto operator()(pred_t p) const
                {
                    return chunk_by_closure<pred_t>(std::move(p));
                }
            };

            template <typename diff_t>
            struct slide_closure : range_adaptor_closure<slide_closure<diff_t>>
            {
                diff_t n_;

                constexpr explicit slide_closure(diff_t n)
                    : n_(n)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return slide_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(n_)
                    );
                }
            };

            struct slide_fn
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                {
                    return slide_view<views::all_t<r>>(views::all(forward<r>(rng)), n);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t n) const
                {
                    return slide_closure<diff_t>(n);
                }
            };

            template <typename diff_t>
            struct stride_closure : range_adaptor_closure<stride_closure<diff_t>>
            {
                diff_t n_;

                constexpr explicit stride_closure(diff_t n)
                    : n_(n)
                {
                }

                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return stride_view<views::all_t<r>>(
                        views::all(forward<r>(rng)),
                        static_cast<range_difference_t<r>>(n_)
                    );
                }
            };

            struct stride_fn
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng, range_difference_t<r> n) const
                {
                    return stride_view<views::all_t<r>>(views::all(forward<r>(rng)), n);
                }

                template <integral diff_t>
                constexpr auto operator()(diff_t n) const
                {
                    return stride_closure<diff_t>(n);
                }
            };

            struct enumerate_fn : range_adaptor_closure<enumerate_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return enumerate_view<views::all_t<r>>(views::all(forward<r>(rng)));
                }
            };

            struct cartesian_product_fn
            {
                template <viewable_range... rs>
                constexpr auto operator()(rs&&... rngs) const
                {
                    return cartesian_product_view<views::all_t<rs>...>(
                        views::all(forward<rs>(rngs))...
                    );
                }
            };

            struct concat_fn
            {
                template <viewable_range... rs>
                constexpr auto operator()(rs&&... rngs) const
                {
                    return concat_view<views::all_t<rs>...>(views::all(forward<rs>(rngs))...);
                }
            };

            struct cache_latest_fn : range_adaptor_closure<cache_latest_fn>
            {
                template <viewable_range r>
                constexpr auto operator()(r&& rng) const
                {
                    return cache_latest_view<views::all_t<r>>(views::all(forward<r>(rng)));
                }
            };
        }

        namespace views
        {
            template <typename t>
            inline constexpr empty_view<t> empty = empty_view<t>();

            inline constexpr views_detail::single_fn single = views_detail::single_fn();
            inline constexpr views_detail::iota_fn iota = views_detail::iota_fn();
            inline constexpr views_detail::indices_fn indices = views_detail::indices_fn();
            inline constexpr views_detail::repeat_fn repeat = views_detail::repeat_fn();
            inline constexpr views_detail::counted_fn counted = views_detail::counted_fn();
            inline constexpr views_detail::transform_fn transform = views_detail::transform_fn();
            inline constexpr views_detail::filter_fn filter = views_detail::filter_fn();
            inline constexpr views_detail::take_fn take = views_detail::take_fn();
            inline constexpr views_detail::take_while_fn take_while = views_detail::take_while_fn();
            inline constexpr views_detail::drop_fn drop = views_detail::drop_fn();
            inline constexpr views_detail::drop_while_fn drop_while = views_detail::drop_while_fn();
            inline constexpr views_detail::slice_fn slice = views_detail::slice_fn();
            inline constexpr views_detail::reverse_fn reverse = views_detail::reverse_fn();
            inline constexpr views_detail::common_fn common = views_detail::common_fn();
            inline constexpr views_detail::as_rvalue_fn as_rvalue = views_detail::as_rvalue_fn();
            inline constexpr views_detail::as_const_fn as_const = views_detail::as_const_fn();
            inline constexpr views_detail::to_input_fn to_input = views_detail::to_input_fn();
            inline constexpr views_detail::to_input_fn as_input = views_detail::to_input_fn();
            inline constexpr views_detail::join_fn join = views_detail::join_fn();
            inline constexpr views_detail::join_with_fn join_with = views_detail::join_with_fn();
            inline constexpr views_detail::split_fn split = views_detail::split_fn();
            inline constexpr views_detail::split_fn lazy_split = views_detail::split_fn();

            template <size_t n>
            inline constexpr views_detail::elements_fn<n> elements = views_detail::elements_fn<n>();

            inline constexpr views_detail::elements_fn<0u> keys = views_detail::elements_fn<0u>();
            inline constexpr views_detail::elements_fn<1u> values = views_detail::elements_fn<1u>();
            inline constexpr views_detail::zip_fn zip = views_detail::zip_fn();
            inline constexpr views_detail::zip_transform_fn zip_transform =
                views_detail::zip_transform_fn();

            template <size_t n>
            inline constexpr views_detail::adjacent_fn<n> adjacent = views_detail::adjacent_fn<n>();

            inline constexpr views_detail::adjacent_fn<2u> pairwise = views_detail::adjacent_fn<2u>();

            template <size_t n>
            inline constexpr views_detail::adjacent_transform_fn<n> adjacent_transform =
                views_detail::adjacent_transform_fn<n>();

            inline constexpr views_detail::adjacent_transform_fn<2u> pairwise_transform =
                views_detail::adjacent_transform_fn<2u>();

            inline constexpr views_detail::chunk_fn chunk = views_detail::chunk_fn();
            inline constexpr views_detail::chunk_by_fn chunk_by = views_detail::chunk_by_fn();
            inline constexpr views_detail::slide_fn slide = views_detail::slide_fn();
            inline constexpr views_detail::stride_fn stride = views_detail::stride_fn();
            inline constexpr views_detail::enumerate_fn enumerate = views_detail::enumerate_fn();
            inline constexpr views_detail::cartesian_product_fn cartesian_product =
                views_detail::cartesian_product_fn();
            inline constexpr views_detail::concat_fn concat = views_detail::concat_fn();
            inline constexpr views_detail::cache_latest_fn cache_latest =
                views_detail::cache_latest_fn();
        }

        template <typename c, input_range r, typename... args>
        [[nodiscard]] constexpr auto to(r&& rng, args&&... a) -> c
        {
            if constexpr (constructible_from<c, r, args...>)
            {
                return c(forward<r>(rng), forward<args>(a)...);
            }
            else if constexpr (constructible_from<c, from_range_t, r, args...>)
            {
                return c(from_range, forward<r>(rng), forward<args>(a)...);
            }
            else if constexpr (common_range<r>
                && constructible_from<c, iterator_t<r>, iterator_t<r>, args...>)
            {
                return c(ranges::begin(rng), ranges::end(rng), forward<args>(a)...);
            }
            else
            {
                c cont(forward<args>(a)...);
                if constexpr (sized_range<r> && requires(c& x, size_t n)
                {
                    x.reserve(n);
                })
                {
                    cont.reserve(static_cast<size_t>(ranges::size(rng)));
                }
                for (auto&& elem : rng)
                {
                    if constexpr (requires
                    {
                        cont.emplace_back(forward<decltype(elem)>(elem));
                    })
                    {
                        cont.emplace_back(forward<decltype(elem)>(elem));
                    }
                    else if constexpr (requires
                    {
                        cont.push_back(forward<decltype(elem)>(elem));
                    })
                    {
                        cont.push_back(forward<decltype(elem)>(elem));
                    }
                    else
                    {
                        cont.insert(cont.end(), forward<decltype(elem)>(elem));
                    }
                }
                return cont;
            }
        }

        namespace detail_to
        {
            template <template <typename...> class c_tmpl, input_range r>
            constexpr auto deduce_container()
            {
                if constexpr (requires
                {
                    typename c_tmpl<range_value_t<r>>;
                })
                {
                    return type_identity<c_tmpl<range_value_t<r>>>();
                }
                else
                {
                    return type_identity<c_tmpl<range_value_t<r>, allocator<range_value_t<r>>>>();
                }
            }

            template <typename c, typename... args>
            struct to_closure : range_adaptor_closure<to_closure<c, args...>>
            {
                tuple<args...> args_;

                constexpr explicit to_closure(args&&... a)
                    : args_(forward<args>(a)...)
                {
                }

                template <input_range r>
                constexpr auto operator()(r&& rng) const -> c
                {
                    return std::apply(
                        [&](auto&&... a)
                        {
                            return ranges::to<c>(forward<r>(rng), forward<decltype(a)>(a)...);
                        },
                        args_
                    );
                }
            };

            template <template <typename...> class c_tmpl, typename... args>
            struct to_tmpl_closure : range_adaptor_closure<to_tmpl_closure<c_tmpl, args...>>
            {
                tuple<args...> args_;

                constexpr explicit to_tmpl_closure(args&&... a)
                    : args_(forward<args>(a)...)
                {
                }

                template <input_range r>
                constexpr auto operator()(r&& rng) const
                {
                    using cont_t = typename decltype(deduce_container<c_tmpl, r>())::type;
                    return std::apply(
                        [&](auto&&... a)
                        {
                            return ranges::to<cont_t>(forward<r>(rng), forward<decltype(a)>(a)...);
                        },
                        args_
                    );
                }
            };
        }

        template <template <typename...> class c_tmpl, input_range r, typename... args>
        [[nodiscard]] constexpr auto to(r&& rng, args&&... a)
        {
            using cont_t = typename decltype(detail_to::deduce_container<c_tmpl, r>())::type;
            return to<cont_t>(forward<r>(rng), forward<args>(a)...);
        }

        template <typename c, typename... args>
        [[nodiscard]] constexpr auto to(args&&... a)
        {
            return detail_to::to_closure<c, args...>(forward<args>(a)...);
        }

        template <template <typename...> class c_tmpl, typename... args>
        [[nodiscard]] constexpr auto to(args&&... a)
        {
            return detail_to::to_tmpl_closure<c_tmpl, args...>(forward<args>(a)...);
        }
    }

    namespace views = ranges::views;

    template <typename ref_t, typename v_t = void, typename alloc_t = void>
    class generator
    {
      public:

        using value_t = conditional_t<is_void_v<v_t>, remove_cvref_t<ref_t>, v_t>;
        using reference_t = conditional_t<is_void_v<v_t>, ref_t&&, ref_t>;
        using yielded = conditional_t<is_reference_v<reference_t>, reference_t, reference_t const&>;

        struct promise_type
        {
            remove_reference_t<yielded>* value_ = nullptr;
            exception_ptr exc_;

            auto get_return_object() noexcept -> generator
            {
                return generator(coroutine_handle<promise_type>::from_promise(*this));
            }

            static constexpr auto initial_suspend() noexcept -> suspend_always
            {
                return suspend_always();
            }

            static constexpr auto final_suspend() noexcept -> suspend_always
            {
                return suspend_always();
            }

            auto yield_value(yielded val) noexcept -> suspend_always
            {
                value_ = addressof(val);
                return suspend_always();
            }

            void return_void() noexcept
            {
            }

            void unhandled_exception()
            {
                exc_ = current_exception();
            }
        };

        class iterator
        {
          public:

            using iterator_category = input_iterator_tag;
            using iterator_concept = input_iterator_tag;
            using value_type = value_t;
            using difference_type = ptrdiff_t;

            constexpr iterator() noexcept = default;

            explicit iterator(coroutine_handle<promise_type> h) noexcept
                : coro_(h)
            {
            }

            iterator(iterator&& other) noexcept
                : coro_(exchange(other.coro_, coroutine_handle<promise_type>()))
            {
            }

            auto operator=(iterator&& other) noexcept -> iterator&
            {
                coro_ = exchange(other.coro_, coroutine_handle<promise_type>());
                return *this;
            }

            [[nodiscard]] auto operator*() const -> yielded
            {
                return static_cast<yielded>(*coro_.promise().value_);
            }

            auto operator++() -> iterator&
            {
                coro_.resume();
                if (coro_.done() && coro_.promise().exc_)
                {
                    rethrow_exception(coro_.promise().exc_);
                }
                return *this;
            }

            void operator++(int)
            {
                ++(*this);
            }

            [[nodiscard]] friend auto operator==(
                iterator const& it,
                default_sentinel_t
            ) noexcept -> bool
            {
                return !it.coro_ || it.coro_.done();
            }

          private:

            coroutine_handle<promise_type> coro_;
        };

        generator() noexcept = default;

        generator(generator&& other) noexcept
            : coro_(exchange(other.coro_, coroutine_handle<promise_type>()))
        {
        }

        auto operator=(generator&& other) noexcept -> generator&
        {
            if (this != &other)
            {
                if (coro_)
                {
                    coro_.destroy();
                }
                coro_ = exchange(other.coro_, coroutine_handle<promise_type>());
            }
            return *this;
        }

        generator(generator const&) = delete;
        auto operator=(generator const&) -> generator& = delete;

        ~generator()
        {
            if (coro_)
            {
                coro_.destroy();
            }
        }

        [[nodiscard]] auto begin() -> iterator
        {
            if (coro_)
            {
                coro_.resume();
                if (coro_.done() && coro_.promise().exc_)
                {
                    rethrow_exception(coro_.promise().exc_);
                }
            }
            return iterator(coro_);
        }

        [[nodiscard]] static constexpr auto end() noexcept -> default_sentinel_t
        {
            return default_sentinel;
        }

      private:

        explicit generator(coroutine_handle<promise_type> h) noexcept
            : coro_(h)
        {
        }

        coroutine_handle<promise_type> coro_;
    };
}
