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
import std.iterator;
import std.ranges;
import std.algorithm;

namespace luna::seq_detail
{
    template <class alloc_t>
    struct alloc_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;
        using size_t_type = typename traits::size_type;

        alloc_t& alloc;
        ptr_t ptr = nullptr;
        size_t_type cap = 0u;

        constexpr alloc_guard(alloc_t& a, ptr_t p, size_t_type c) noexcept
            : alloc(a)
            , ptr(p)
            , cap(c)
        {
        }

        constexpr ~alloc_guard()
        {
            if (ptr != nullptr)
            {
                traits::deallocate(alloc, ptr, cap);
            }
        }

        constexpr ptr_t release() noexcept
        {
            ptr_t out = ptr;
            ptr = nullptr;
            cap = 0u;
            return out;
        }
    };

    template <class alloc_t>
    struct range_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;
        using size_t_type = typename traits::size_type;

        alloc_t& alloc;
        ptr_t ptr = nullptr;
        size_t_type built = 0u;

        constexpr range_guard(alloc_t& a, ptr_t p) noexcept
            : alloc(a)
            , ptr(p)
            , built(0u)
        {
        }

        constexpr ~range_guard()
        {
            if (ptr != nullptr)
            {
                for (size_t_type i = built; i > 0u; --i)
                {
                    traits::destroy(alloc, std::to_address(ptr + (i - 1u)));
                }
            }
        }

        constexpr void release() noexcept
        {
            ptr = nullptr;
            built = 0u;
        }
    };

    template <class alloc_t>
    struct buf_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;
        using size_t_type = typename traits::size_type;

        alloc_t& alloc;
        ptr_t ptr = nullptr;
        size_t_type cap = 0u;
        size_t_type front_skip = 0u;
        size_t_type built = 0u;

        constexpr buf_guard(alloc_t& a, ptr_t p, size_t_type c, size_t_type f = 0u) noexcept
            : alloc(a)
            , ptr(p)
            , cap(c)
            , front_skip(f)
            , built(0u)
        {
        }

        constexpr ~buf_guard()
        {
            if (ptr != nullptr)
            {
                for (size_t_type i = built; i > 0u; --i)
                {
                    traits::destroy(alloc, std::to_address(ptr + front_skip + (i - 1u)));
                }
                traits::deallocate(alloc, ptr, cap);
            }
        }

        constexpr ptr_t release() noexcept
        {
            ptr_t out = ptr;
            ptr = nullptr;
            cap = 0u;
            front_skip = 0u;
            built = 0u;
            return out;
        }
    };

    template <class alloc_t>
    struct slot_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;

        alloc_t& alloc;
        ptr_t ptr = nullptr;
        bool active = false;

        constexpr slot_guard(alloc_t& a, ptr_t p) noexcept
            : alloc(a)
            , ptr(p)
            , active(true)
        {
        }

        constexpr ~slot_guard()
        {
            if (active && ptr != nullptr)
            {
                traits::destroy(alloc, std::to_address(ptr));
            }
        }

        constexpr void release() noexcept
        {
            active = false;
        }
    };

    template <class alloc_t>
    struct node_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;

        alloc_t& alloc;
        ptr_t ptr = nullptr;
        bool constructed = false;

        constexpr node_guard(alloc_t& a, ptr_t p) noexcept
            : alloc(a)
            , ptr(p)
            , constructed(false)
        {
        }

        constexpr ~node_guard()
        {
            if (ptr != nullptr)
            {
                if (constructed)
                {
                    traits::destroy(alloc, std::to_address(ptr));
                }
                traits::deallocate(alloc, ptr, 1u);
            }
        }

        constexpr ptr_t release() noexcept
        {
            ptr_t out = ptr;
            ptr = nullptr;
            constructed = false;
            return out;
        }
    };

    template <class t>
    constexpr decltype(auto) move_if_noexcept_impl(t& x) noexcept
    {
        if constexpr (std::is_nothrow_move_constructible_v<t> || !std::is_copy_constructible_v<t>)
        {
            return std::move(x);
        }
        else
        {
            return static_cast<const t&>(x);
        }
    }

    template <class it1, class it2>
    [[nodiscard]] constexpr auto seq_equal(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2
    ) -> bool
    {
        while (first1 != last1 && first2 != last2)
        {
            if (!(*first1 == *first2))
            {
                return false;
            }
            ++first1;
            ++first2;
        }
        return first1 == last1 && first2 == last2;
    }

    template <class it1, class it2>
    [[nodiscard]] constexpr auto seq_cmp_3way(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2
    )
    {
        while (first1 != last1 && first2 != last2)
        {
            auto c = (*first1 <=> *first2);
            if (c != 0)
            {
                return c;
            }
            ++first1;
            ++first2;
        }
        return (first1 != last1) <=> (first2 != last2);
    }

    template <class t, class... args>
    struct has_mem_construct : std::false_type
    {
    };

    template <unsigned long long n>
    using smallest_size_t = std::conditional_t<
        (n <= 0xFFull),
        std::uint8_t,
        std::conditional_t<
            (n <= 0xFFFFull),
            std::uint16_t,
            std::conditional_t<(n <= 0xFFFFFFFFull), std::uint32_t, std::uint64_t>>>;
}

export namespace std
{
    // -------------------------------------------------------------------------
    // std::array<t, n>
    // -------------------------------------------------------------------------

    template <class t, size_t n>
    struct array
    {
        using value_type = t;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = value_type*;
        using const_pointer = const value_type*;
        using iterator = value_type*;
        using const_iterator = const value_type*;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        t elems[n];

        constexpr void fill(const t& u)
        {
            for (size_t i = 0u; i < n; ++i)
            {
                elems[i] = u;
            }
        }

        constexpr void swap(array& other) noexcept(is_nothrow_swappable_v<t>)
        {
            for (size_t i = 0u; i < n; ++i)
            {
                std::swap(elems[i], other.elems[i]);
            }
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return elems;
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return elems;
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return elems + n;
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return elems + n;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return elems;
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return elems + n;
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept
        {
            return rbegin();
        }

        [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept
        {
            return rend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return false;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return n;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return n;
        }

        [[nodiscard]] constexpr reference operator[](size_type i) noexcept
        {
            return elems[i];
        }

        [[nodiscard]] constexpr const_reference operator[](size_type i) const noexcept
        {
            return elems[i];
        }

        [[nodiscard]] constexpr reference at(size_type i)
        {
            if (i >= n)
            {
                throw out_of_range("array::at");
            }
            return elems[i];
        }

        [[nodiscard]] constexpr const_reference at(size_type i) const
        {
            if (i >= n)
            {
                throw out_of_range("array::at");
            }
            return elems[i];
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return elems[0u];
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return elems[0u];
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return elems[n - 1u];
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return elems[n - 1u];
        }

        [[nodiscard]] constexpr pointer data() noexcept
        {
            return elems;
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return elems;
        }
    };

    template <class t>
    struct array<t, 0u>
    {
        using value_type = t;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = value_type*;
        using const_pointer = const value_type*;
        using iterator = value_type*;
        using const_iterator = const value_type*;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        unsigned char empty_byte;

        constexpr void fill(const t&)
        {
        }

        constexpr void swap(array&) noexcept
        {
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept
        {
            return rbegin();
        }

        [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept
        {
            return rend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return true;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return 0u;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return 0u;
        }

        [[nodiscard]] constexpr reference operator[](size_type) noexcept
        {
            return *static_cast<pointer>(nullptr);
        }

        [[nodiscard]] constexpr const_reference operator[](size_type) const noexcept
        {
            return *static_cast<const_pointer>(nullptr);
        }

        [[nodiscard]] constexpr reference at(size_type)
        {
            throw out_of_range("array<t, 0>::at");
        }

        [[nodiscard]] constexpr const_reference at(size_type) const
        {
            throw out_of_range("array<t, 0>::at");
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return *static_cast<pointer>(nullptr);
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return *static_cast<const_pointer>(nullptr);
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return *static_cast<pointer>(nullptr);
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return *static_cast<const_pointer>(nullptr);
        }

        [[nodiscard]] constexpr pointer data() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return nullptr;
        }
    };

    template <class t, class... u>
        requires (is_same_v<t, u> && ...)
    array(t, u...) -> array<t, 1u + sizeof...(u)>;

    template <class t, size_t n>
    [[nodiscard]] constexpr bool operator==(const array<t, n>& lhs, const array<t, n>& rhs)
    {
        return luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, size_t n>
    [[nodiscard]] constexpr auto operator<=>(const array<t, n>& lhs, const array<t, n>& rhs)
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, size_t n>
    constexpr void swap(array<t, n>& lhs, array<t, n>& rhs) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <size_t i, class t, size_t n>
    [[nodiscard]] constexpr t& get(array<t, n>& a) noexcept
    {
        static_assert(i < n, "array index out of bounds");
        return a.elems[i];
    }

    template <size_t i, class t, size_t n>
    [[nodiscard]] constexpr const t& get(const array<t, n>& a) noexcept
    {
        static_assert(i < n, "array index out of bounds");
        return a.elems[i];
    }

    template <size_t i, class t, size_t n>
    [[nodiscard]] constexpr t&& get(array<t, n>&& a) noexcept
    {
        static_assert(i < n, "array index out of bounds");
        return std::move(a.elems[i]);
    }

    template <size_t i, class t, size_t n>
    [[nodiscard]] constexpr const t&& get(const array<t, n>&& a) noexcept
    {
        static_assert(i < n, "array index out of bounds");
        return std::move(a.elems[i]);
    }

    template <class t>
    struct tuple_size;

    template <size_t i, class t>
    struct tuple_element;

    template <class t, size_t n>
    struct tuple_size<array<t, n>> : integral_constant<size_t, n>
    {
    };

    template <size_t i, class t, size_t n>
    struct tuple_element<i, array<t, n>>
    {
        static_assert(i < n, "array index out of bounds");
        using type = t;
    };

    template <class t, size_t n>
    [[nodiscard]] constexpr array<remove_cv_t<t>, n> to_array(t (&a)[n])
    {
        array<remove_cv_t<t>, n> out;
        for (size_t i = 0u; i < n; ++i)
        {
            out.elems[i] = a[i];
        }
        return out;
    }

    template <class t, size_t n>
    [[nodiscard]] constexpr array<remove_cv_t<t>, n> to_array(t (&&a)[n])
    {
        array<remove_cv_t<t>, n> out;
        for (size_t i = 0u; i < n; ++i)
        {
            out.elems[i] = std::move(a[i]);
        }
        return out;
    }

    // -------------------------------------------------------------------------
    // std::vector<t, alloc>
    // -------------------------------------------------------------------------

    template <class t, class alloc = allocator<t>>
    class vector
    {
        static_assert(
            !is_const_v<t> && !is_reference_v<t>,
            "std::vector element type must be a non-const object type"
        );
        static_assert(
            is_same_v<t, typename allocator_traits<alloc>::value_type>,
            "std::vector allocator::value_type must match T"
        );

    public:
        using value_type = t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;
        using iterator = pointer;
        using const_iterator = const_pointer;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        pointer begin_ = nullptr;
        pointer end_ = nullptr;
        pointer cap_end_ = nullptr;
        [[no_unique_address]] alloc alloc_;

        constexpr void check_len(size_type n) const
        {
            if (n > max_size())
            {
                throw length_error("vector: length exceeds max_size");
            }
        }

        [[nodiscard]] constexpr size_type calc_grow(size_type min_cap) const
        {
            check_len(min_cap);
            size_type cur = capacity();
            size_type ms = max_size();
            if (cur >= ms / 2u)
            {
                return ms;
            }
            size_type doubled = cur * 2u;
            return doubled < min_cap ? min_cap : doubled;
        }

        constexpr void destroy_range(pointer first, pointer last) noexcept
        {
            for (pointer p = last; p != first; --p)
            {
                alloc_traits::destroy(alloc_, to_address(p - 1u));
            }
        }

        constexpr void release_storage() noexcept
        {
            if (begin_ != nullptr)
            {
                destroy_range(begin_, end_);
                alloc_traits::deallocate(alloc_, begin_, static_cast<size_type>(cap_end_ - begin_));
                begin_ = nullptr;
                end_ = nullptr;
                cap_end_ = nullptr;
            }
        }

        constexpr void reallocate_to(size_type new_cap)
        {
            size_type old_sz = size();
            pointer raw = alloc_traits::allocate(alloc_, new_cap);
            luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, new_cap);
            for (size_type i = 0u; i < old_sz; ++i)
            {
                alloc_traits::construct(
                    alloc_,
                    to_address(raw + i),
                    luna::seq_detail::move_if_noexcept_impl(begin_[i])
                );
                ++guard.built;
            }
            release_storage();
            begin_ = guard.release();
            end_ = begin_ + old_sz;
            cap_end_ = begin_ + new_cap;
        }

        template <class... args>
        constexpr iterator emplace_realloc(size_type idx, args&&... a)
        {
            size_type old_sz = size();
            size_type new_cap = calc_grow(old_sz + 1u);
            pointer raw = alloc_traits::allocate(alloc_, new_cap);
            luna::seq_detail::alloc_guard<alloc> buf_owner(alloc_, raw, new_cap);
            alloc_traits::construct(alloc_, to_address(raw + idx), std::forward<args>(a)...);
            luna::seq_detail::slot_guard<alloc> mid_guard(alloc_, raw + idx);
            luna::seq_detail::range_guard<alloc> prefix_guard(alloc_, raw);
            for (size_type i = 0u; i < idx; ++i)
            {
                alloc_traits::construct(
                    alloc_,
                    to_address(raw + i),
                    luna::seq_detail::move_if_noexcept_impl(begin_[i])
                );
                ++prefix_guard.built;
            }
            luna::seq_detail::range_guard<alloc> suffix_guard(alloc_, raw + idx + 1u);
            for (size_type i = idx; i < old_sz; ++i)
            {
                alloc_traits::construct(
                    alloc_,
                    to_address(raw + i + 1u),
                    luna::seq_detail::move_if_noexcept_impl(begin_[i])
                );
                ++suffix_guard.built;
            }
            suffix_guard.release();
            prefix_guard.release();
            mid_guard.release();
            buf_owner.release();
            release_storage();
            begin_ = raw;
            end_ = begin_ + old_sz + 1u;
            cap_end_ = begin_ + new_cap;
            return begin_ + idx;
        }

        constexpr void copy_assign_impl(const vector& other, true_type)
        {
            if (alloc_ != other.alloc_)
            {
                size_type n = other.size();
                if (n == 0u)
                {
                    release_storage();
                    alloc_ = other.alloc_;
                    return;
                }
                alloc next_alloc = other.alloc_;
                pointer raw = alloc_traits::allocate(next_alloc, n);
                luna::seq_detail::buf_guard<alloc> guard(next_alloc, raw, n);
                for (size_type i = 0u; i < n; ++i)
                {
                    alloc_traits::construct(next_alloc, to_address(raw + i), other.begin_[i]);
                    ++guard.built;
                }
                release_storage();
                alloc_ = std::move(next_alloc);
                begin_ = guard.release();
                end_ = begin_ + n;
                cap_end_ = begin_ + n;
                return;
            }
            assign(other.begin(), other.end());
        }

        constexpr void copy_assign_impl(const vector& other, false_type)
        {
            assign(other.begin(), other.end());
        }

        constexpr void move_assign_impl(vector& other, true_type) noexcept
        {
            release_storage();
            alloc_ = std::move(other.alloc_);
            begin_ = other.begin_;
            end_ = other.end_;
            cap_end_ = other.cap_end_;
            other.begin_ = nullptr;
            other.end_ = nullptr;
            other.cap_end_ = nullptr;
        }

        constexpr void move_assign_impl(vector& other, false_type)
        {
            if (alloc_ == other.alloc_)
            {
                release_storage();
                begin_ = other.begin_;
                end_ = other.end_;
                cap_end_ = other.cap_end_;
                other.begin_ = nullptr;
                other.end_ = nullptr;
                other.cap_end_ = nullptr;
            }
            else
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
        }

    public:
        constexpr vector() noexcept(noexcept(alloc()))
            : alloc_()
        {
        }

        constexpr explicit vector(const alloc& a) noexcept
            : alloc_(a)
        {
        }

        constexpr explicit vector(size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            check_len(count);
            if (count != 0u)
            {
                pointer raw = alloc_traits::allocate(alloc_, count);
                luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, count);
                for (size_type i = 0u; i < count; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(raw + i));
                    ++guard.built;
                }
                begin_ = guard.release();
                end_ = begin_ + count;
                cap_end_ = end_;
            }
        }

        constexpr vector(size_type count, const t& value, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr vector(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(first, last);
        }

        constexpr vector(const vector& other)
            : alloc_(alloc_traits::select_on_container_copy_construction(other.alloc_))
        {
            size_type n = other.size();
            if (n != 0u)
            {
                pointer raw = alloc_traits::allocate(alloc_, n);
                luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, n);
                for (size_type i = 0u; i < n; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(raw + i), other.begin_[i]);
                    ++guard.built;
                }
                begin_ = guard.release();
                end_ = begin_ + n;
                cap_end_ = end_;
            }
        }

        constexpr vector(const vector& other, const alloc& a)
            : alloc_(a)
        {
            size_type n = other.size();
            if (n != 0u)
            {
                pointer raw = alloc_traits::allocate(alloc_, n);
                luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, n);
                for (size_type i = 0u; i < n; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(raw + i), other.begin_[i]);
                    ++guard.built;
                }
                begin_ = guard.release();
                end_ = begin_ + n;
                cap_end_ = end_;
            }
        }

        constexpr vector(vector&& other) noexcept
            : begin_(other.begin_)
            , end_(other.end_)
            , cap_end_(other.cap_end_)
            , alloc_(std::move(other.alloc_))
        {
            other.begin_ = nullptr;
            other.end_ = nullptr;
            other.cap_end_ = nullptr;
        }

        constexpr vector(vector&& other, const alloc& a)
            : alloc_(a)
        {
            if (alloc_ == other.alloc_)
            {
                begin_ = other.begin_;
                end_ = other.end_;
                cap_end_ = other.cap_end_;
                other.begin_ = nullptr;
                other.end_ = nullptr;
                other.cap_end_ = nullptr;
            }
            else
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
        }

        constexpr vector(initializer_list<t> il, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr vector(from_range_t, r&& rg, const alloc& a = alloc())
            : alloc_(a)
        {
            assign_range(std::forward<r>(rg));
        }

        constexpr ~vector()
        {
            release_storage();
        }

        constexpr vector& operator=(const vector& other)
        {
            if (this != &other)
            {
                using pocca = typename alloc_traits::propagate_on_container_copy_assignment;
                copy_assign_impl(other, pocca());
            }
            return *this;
        }

        constexpr vector& operator=(vector&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                using pocma = typename alloc_traits::propagate_on_container_move_assignment;
                move_assign_impl(other, pocma());
            }
            return *this;
        }

        constexpr vector& operator=(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            check_len(count);
            if (count > capacity())
            {
                t staged(value);
                pointer raw = alloc_traits::allocate(alloc_, count);
                luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, count);
                for (size_type i = 0u; i < count; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(raw + i), staged);
                    ++guard.built;
                }
                release_storage();
                begin_ = guard.release();
                end_ = begin_ + count;
                cap_end_ = end_;
                return;
            }
            t staged(value);
            size_type cur = size();
            size_type overlap = cur < count ? cur : count;
            for (size_type i = 0u; i < overlap; ++i)
            {
                begin_[i] = staged;
            }
            if (count > cur)
            {
                for (size_type i = cur; i < count; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(begin_ + i), staged);
                    ++end_;
                }
            }
            else if (count < cur)
            {
                destroy_range(begin_ + count, end_);
                end_ = begin_ + count;
            }
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            if constexpr (forward_iterator<input_it>)
            {
                size_type n = static_cast<size_type>(distance(first, last));
                check_len(n);
                if (n > capacity())
                {
                    pointer raw = alloc_traits::allocate(alloc_, n);
                    luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, n);
                    for (size_type i = 0u; first != last; ++first, ++i)
                    {
                        alloc_traits::construct(alloc_, to_address(raw + i), *first);
                        ++guard.built;
                    }
                    release_storage();
                    begin_ = guard.release();
                    end_ = begin_ + n;
                    cap_end_ = end_;
                    return;
                }
                size_type cur = size();
                size_type i = 0u;
                for (; i < cur && first != last; ++i, ++first)
                {
                    begin_[i] = *first;
                }
                if (first != last)
                {
                    for (; first != last; ++first)
                    {
                        alloc_traits::construct(alloc_, to_address(end_), *first);
                        ++end_;
                    }
                }
                else if (i < cur)
                {
                    destroy_range(begin_ + i, end_);
                    end_ = begin_ + i;
                }
            }
            else
            {
                clear();
                for (; first != last; ++first)
                {
                    emplace_back(*first);
                }
            }
        }

        constexpr void assign(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void assign_range(r&& rg)
        {
            if constexpr (ranges::sized_range<r> || ranges::forward_range<r>)
            {
                size_type n = static_cast<size_type>(ranges::distance(rg));
                check_len(n);
                if (n > capacity())
                {
                    pointer raw = alloc_traits::allocate(alloc_, n);
                    luna::seq_detail::buf_guard<alloc> guard(alloc_, raw, n);
                    size_type i = 0u;
                    for (auto&& val : rg)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(raw + i),
                            std::forward<decltype(val)>(val)
                        );
                        ++guard.built;
                        ++i;
                    }
                    release_storage();
                    begin_ = guard.release();
                    end_ = begin_ + n;
                    cap_end_ = end_;
                    return;
                }
                size_type cur = size();
                size_type i = 0u;
                auto it = ranges::begin(rg);
                auto last = ranges::end(rg);
                for (; i < cur && it != last; ++i, ++it)
                {
                    begin_[i] = *it;
                }
                if (it != last)
                {
                    for (; it != last; ++it)
                    {
                        alloc_traits::construct(alloc_, to_address(end_), *it);
                        ++end_;
                    }
                }
                else if (i < cur)
                {
                    destroy_range(begin_ + i, end_);
                    end_ = begin_ + i;
                }
            }
            else
            {
                clear();
                for (auto&& val : rg)
                {
                    emplace_back(std::forward<decltype(val)>(val));
                }
            }
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return alloc_;
        }

        [[nodiscard]] constexpr reference at(size_type pos)
        {
            if (pos >= size())
            {
                throw out_of_range("vector::at");
            }
            return begin_[pos];
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= size())
            {
                throw out_of_range("vector::at");
            }
            return begin_[pos];
        }

        [[nodiscard]] constexpr reference operator[](size_type pos) noexcept
        {
            return begin_[pos];
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return begin_[pos];
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return begin_[0u];
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return begin_[0u];
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return *(end_ - 1u);
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return *(end_ - 1u);
        }

        [[nodiscard]] constexpr t* data() noexcept
        {
            return to_address(begin_);
        }

        [[nodiscard]] constexpr const t* data() const noexcept
        {
            return to_address(begin_);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return begin_;
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return begin_;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return begin_;
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return end_;
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return end_;
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return end_;
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end_);
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end_);
        }

        [[nodiscard]] constexpr const_reverse_iterator crbegin() const noexcept
        {
            return rbegin();
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin_);
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin_);
        }

        [[nodiscard]] constexpr const_reverse_iterator crend() const noexcept
        {
            return rend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return begin_ == end_;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return static_cast<size_type>(end_ - begin_);
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            size_type amax = alloc_traits::max_size(alloc_);
            size_type dmax =
                static_cast<size_type>(numeric_limits<difference_type>::max()) / sizeof(t);
            size_type m = amax < dmax ? amax : dmax;
            return m > 1u ? (m - 1u) : 0u;
        }

        constexpr void reserve(size_type new_cap)
        {
            check_len(new_cap);
            if (new_cap > capacity())
            {
                reallocate_to(new_cap);
            }
        }

        [[nodiscard]] constexpr size_type capacity() const noexcept
        {
            return static_cast<size_type>(cap_end_ - begin_);
        }

        constexpr void shrink_to_fit()
        {
            size_type sz = size();
            if (sz < capacity())
            {
                if (sz == 0u)
                {
                    release_storage();
                }
                else
                {
                    reallocate_to(sz);
                }
            }
        }

        constexpr void clear() noexcept
        {
            destroy_range(begin_, end_);
            end_ = begin_;
        }

        template <class... args>
        constexpr iterator emplace(const_iterator pos, args&&... a)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            if (end_ == cap_end_)
            {
                return emplace_realloc(idx, std::forward<args>(a)...);
            }
            if (idx == size())
            {
                alloc_traits::construct(alloc_, to_address(end_), std::forward<args>(a)...);
                ++end_;
                return begin_ + idx;
            }
            t staged(std::forward<args>(a)...);
            alloc_traits::construct(alloc_, to_address(end_), std::move(*(end_ - 1u)));
            ++end_;
            for (size_type i = size() - 2u; i > idx; --i)
            {
                begin_[i] = std::move(begin_[i - 1u]);
            }
            begin_[idx] = std::move(staged);
            return begin_ + idx;
        }

        constexpr iterator insert(const_iterator pos, const t& value)
        {
            return emplace(pos, value);
        }

        constexpr iterator insert(const_iterator pos, t&& value)
        {
            return emplace(pos, std::move(value));
        }

        constexpr iterator insert(const_iterator pos, size_type count, const t& value)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            if (count == 0u)
            {
                return begin_ + idx;
            }
            size_type old_sz = size();
            if (count > max_size() - old_sz)
            {
                throw length_error("vector::insert");
            }
            if (old_sz + count > capacity())
            {
                t staged(value);
                size_type new_cap = calc_grow(old_sz + count);
                pointer raw = alloc_traits::allocate(alloc_, new_cap);
                luna::seq_detail::alloc_guard<alloc> buf_owner(alloc_, raw, new_cap);
                luna::seq_detail::range_guard<alloc> ins_guard(alloc_, raw + idx);
                for (size_type k = 0u; k < count; ++k)
                {
                    alloc_traits::construct(alloc_, to_address(raw + idx + k), staged);
                    ++ins_guard.built;
                }
                luna::seq_detail::range_guard<alloc> pre_guard(alloc_, raw);
                for (size_type i = 0u; i < idx; ++i)
                {
                    alloc_traits::construct(
                        alloc_,
                        to_address(raw + i),
                        luna::seq_detail::move_if_noexcept_impl(begin_[i])
                    );
                    ++pre_guard.built;
                }
                luna::seq_detail::range_guard<alloc> suf_guard(alloc_, raw + idx + count);
                for (size_type i = idx; i < old_sz; ++i)
                {
                    alloc_traits::construct(
                        alloc_,
                        to_address(raw + i + count),
                        luna::seq_detail::move_if_noexcept_impl(begin_[i])
                    );
                    ++suf_guard.built;
                }
                suf_guard.release();
                pre_guard.release();
                ins_guard.release();
                buf_owner.release();
                release_storage();
                begin_ = raw;
                end_ = begin_ + old_sz + count;
                cap_end_ = begin_ + new_cap;
                return begin_ + idx;
            }
            t staged(value);
            size_type elems_after = old_sz - idx;
            pointer old_end = end_;
            if (elems_after > count)
            {
                for (size_type i = 0u; i < count; ++i)
                {
                    alloc_traits::construct(
                        alloc_,
                        to_address(end_),
                        std::move(*(old_end - count + i))
                    );
                    ++end_;
                }
                for (size_type i = elems_after; i > count; --i)
                {
                    begin_[idx + i - 1u] = std::move(begin_[idx + i - count - 1u]);
                }
                for (size_type i = 0u; i < count; ++i)
                {
                    begin_[idx + i] = staged;
                }
            }
            else
            {
                size_type extra_fill = count - elems_after;
                for (size_type i = 0u; i < extra_fill; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(end_), staged);
                    ++end_;
                }
                for (size_type i = 0u; i < elems_after; ++i)
                {
                    alloc_traits::construct(alloc_, to_address(end_), std::move(begin_[idx + i]));
                    ++end_;
                }
                for (size_type i = 0u; i < elems_after; ++i)
                {
                    begin_[idx + i] = staged;
                }
            }
            return begin_ + idx;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert(const_iterator pos, input_it first, input_it last)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            if constexpr (forward_iterator<input_it>)
            {
                size_type count = static_cast<size_type>(distance(first, last));
                if (count == 0u)
                {
                    return begin_ + idx;
                }
                size_type old_sz = size();
                if (count > max_size() - old_sz)
                {
                    throw length_error("vector::insert");
                }
                if (old_sz + count > capacity())
                {
                    size_type new_cap = calc_grow(old_sz + count);
                    pointer raw = alloc_traits::allocate(alloc_, new_cap);
                    luna::seq_detail::alloc_guard<alloc> buf_owner(alloc_, raw, new_cap);
                    luna::seq_detail::range_guard<alloc> ins_guard(alloc_, raw + idx);
                    for (size_type k = 0u; first != last; ++first, ++k)
                    {
                        alloc_traits::construct(alloc_, to_address(raw + idx + k), *first);
                        ++ins_guard.built;
                    }
                    luna::seq_detail::range_guard<alloc> pre_guard(alloc_, raw);
                    for (size_type i = 0u; i < idx; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(raw + i),
                            luna::seq_detail::move_if_noexcept_impl(begin_[i])
                        );
                        ++pre_guard.built;
                    }
                    luna::seq_detail::range_guard<alloc> suf_guard(alloc_, raw + idx + count);
                    for (size_type i = idx; i < old_sz; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(raw + i + count),
                            luna::seq_detail::move_if_noexcept_impl(begin_[i])
                        );
                        ++suf_guard.built;
                    }
                    suf_guard.release();
                    pre_guard.release();
                    ins_guard.release();
                    buf_owner.release();
                    release_storage();
                    begin_ = raw;
                    end_ = begin_ + old_sz + count;
                    cap_end_ = begin_ + new_cap;
                    return begin_ + idx;
                }
                vector tmp(first, last, alloc_);
                size_type elems_after = old_sz - idx;
                pointer old_end = end_;
                if (elems_after > count)
                {
                    for (size_type i = 0u; i < count; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(end_),
                            std::move(*(old_end - count + i))
                        );
                        ++end_;
                    }
                    for (size_type i = elems_after; i > count; --i)
                    {
                        begin_[idx + i - 1u] = std::move(begin_[idx + i - count - 1u]);
                    }
                    for (size_type i = 0u; i < count; ++i)
                    {
                        begin_[idx + i] = std::move(tmp[i]);
                    }
                }
                else
                {
                    size_type extra = count - elems_after;
                    for (size_type i = 0u; i < extra; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(end_),
                            std::move(tmp[elems_after + i])
                        );
                        ++end_;
                    }
                    for (size_type i = 0u; i < elems_after; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(end_),
                            std::move(begin_[idx + i])
                        );
                        ++end_;
                    }
                    for (size_type i = 0u; i < elems_after; ++i)
                    {
                        begin_[idx + i] = std::move(tmp[i]);
                    }
                }
                return begin_ + idx;
            }
            vector tmp(first, last, alloc_);
            return insert(pos, make_move_iterator(tmp.begin()), make_move_iterator(tmp.end()));
        }

        constexpr iterator insert(const_iterator pos, initializer_list<t> il)
        {
            return insert(pos, il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr iterator insert_range(const_iterator pos, r&& rg)
        {
            vector tmp(from_range, std::forward<r>(rg), alloc_);
            return insert(pos, make_move_iterator(tmp.begin()), make_move_iterator(tmp.end()));
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            for (size_type i = idx + 1u; i < size(); ++i)
            {
                begin_[i - 1u] = std::move(begin_[i]);
            }
            --end_;
            alloc_traits::destroy(alloc_, to_address(end_));
            return begin_ + idx;
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            size_type idx = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            if (cnt == 0u)
            {
                return begin_ + idx;
            }
            size_type cur = size();
            for (size_type i = idx + cnt; i < cur; ++i)
            {
                begin_[i - cnt] = std::move(begin_[i]);
            }
            pointer new_end = end_ - cnt;
            destroy_range(new_end, end_);
            end_ = new_end;
            return begin_ + idx;
        }

        constexpr void push_back(const t& value)
        {
            emplace_back(value);
        }

        constexpr void push_back(t&& value)
        {
            emplace_back(std::move(value));
        }

        template <class... args>
        constexpr reference emplace_back(args&&... a)
        {
            if (end_ != cap_end_)
            {
                alloc_traits::construct(alloc_, to_address(end_), std::forward<args>(a)...);
                ++end_;
                return *(end_ - 1u);
            }
            return *emplace_realloc(size(), std::forward<args>(a)...);
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void append_range(r&& rg)
        {
            if constexpr (ranges::sized_range<r>)
            {
                size_type n = static_cast<size_type>(ranges::size(rg));
                size_type cur = size();
                if (n > max_size() - cur)
                {
                    throw length_error("vector::append_range");
                }
                reserve(cur + n);
            }
            for (auto&& val : rg)
            {
                emplace_back(std::forward<decltype(val)>(val));
            }
        }

        constexpr void pop_back() noexcept
        {
            if (end_ != begin_)
            {
                --end_;
                alloc_traits::destroy(alloc_, to_address(end_));
            }
        }

        constexpr void resize(size_type count)
        {
            size_type cur = size();
            if (count < cur)
            {
                destroy_range(begin_ + count, end_);
                end_ = begin_ + count;
            }
            else if (count > cur)
            {
                check_len(count);
                if (count > capacity())
                {
                    size_type new_cap = calc_grow(count);
                    pointer raw = alloc_traits::allocate(alloc_, new_cap);
                    luna::seq_detail::alloc_guard<alloc> buf_owner(alloc_, raw, new_cap);
                    luna::seq_detail::range_guard<alloc> add_guard(alloc_, raw + cur);
                    for (size_type i = cur; i < count; ++i)
                    {
                        alloc_traits::construct(alloc_, to_address(raw + i));
                        ++add_guard.built;
                    }
                    luna::seq_detail::range_guard<alloc> mv_guard(alloc_, raw);
                    for (size_type i = 0u; i < cur; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(raw + i),
                            luna::seq_detail::move_if_noexcept_impl(begin_[i])
                        );
                        ++mv_guard.built;
                    }
                    mv_guard.release();
                    add_guard.release();
                    buf_owner.release();
                    release_storage();
                    begin_ = raw;
                    end_ = begin_ + count;
                    cap_end_ = begin_ + new_cap;
                }
                else
                {
                    size_type added = 0u;
                    for (size_type i = cur; i < count; ++i)
                    {
                        alloc_traits::construct(alloc_, to_address(begin_ + i));
                        ++end_;
                        ++added;
                    }
                    (void)added;
                }
            }
        }

        constexpr void resize(size_type count, const value_type& value)
        {
            size_type cur = size();
            if (count < cur)
            {
                destroy_range(begin_ + count, end_);
                end_ = begin_ + count;
            }
            else if (count > cur)
            {
                check_len(count);
                t staged(value);
                if (count > capacity())
                {
                    size_type new_cap = calc_grow(count);
                    pointer raw = alloc_traits::allocate(alloc_, new_cap);
                    luna::seq_detail::alloc_guard<alloc> buf_owner(alloc_, raw, new_cap);
                    luna::seq_detail::range_guard<alloc> add_guard(alloc_, raw + cur);
                    for (size_type i = cur; i < count; ++i)
                    {
                        alloc_traits::construct(alloc_, to_address(raw + i), staged);
                        ++add_guard.built;
                    }
                    luna::seq_detail::range_guard<alloc> mv_guard(alloc_, raw);
                    for (size_type i = 0u; i < cur; ++i)
                    {
                        alloc_traits::construct(
                            alloc_,
                            to_address(raw + i),
                            luna::seq_detail::move_if_noexcept_impl(begin_[i])
                        );
                        ++mv_guard.built;
                    }
                    mv_guard.release();
                    add_guard.release();
                    buf_owner.release();
                    release_storage();
                    begin_ = raw;
                    end_ = begin_ + count;
                    cap_end_ = begin_ + new_cap;
                }
                else
                {
                    for (size_type i = cur; i < count; ++i)
                    {
                        alloc_traits::construct(alloc_, to_address(begin_ + i), staged);
                        ++end_;
                    }
                }
            }
        }

        constexpr void swap(vector& other) noexcept(
            alloc_traits::propagate_on_container_swap::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (alloc_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(begin_, other.begin_);
            std::swap(end_, other.end_);
            std::swap(cap_end_, other.cap_end_);
        }
    };

    static_assert(sizeof(vector<int>) == 24u);
    static_assert(alignof(vector<int>) == 8u);

    template <class t, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const vector<t, alloc>& lhs,
        const vector<t, alloc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const vector<t, alloc>& lhs,
        const vector<t, alloc>& rhs
    )
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    constexpr void swap(vector<t, alloc>& lhs, vector<t, alloc>& rhs) noexcept(
        noexcept(lhs.swap(rhs))
    )
    {
        lhs.swap(rhs);
    }

    template <class t, class alloc, class u>
    constexpr typename vector<t, alloc>::size_type erase(vector<t, alloc>& c, const u& value)
    {
        auto it = remove(c.begin(), c.end(), value);
        auto r = static_cast<typename vector<t, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    template <class t, class alloc, class pred>
    constexpr typename vector<t, alloc>::size_type erase_if(vector<t, alloc>& c, pred p)
    {
        auto it = remove_if(c.begin(), c.end(), p);
        auto r = static_cast<typename vector<t, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    // -------------------------------------------------------------------------
    // std::vector<bool, alloc> specialization
    // -------------------------------------------------------------------------

    template <class alloc>
    class vector<bool, alloc>
    {
        static_assert(
            is_same_v<bool, typename allocator_traits<alloc>::value_type>,
            "std::vector<bool> allocator::value_type must be bool"
        );

    public:
        using value_type = bool;
        using allocator_type = alloc;
        using word_type = unsigned long long;
        using word_alloc = typename allocator_traits<alloc>::template rebind_alloc<word_type>;
        using word_traits = allocator_traits<word_alloc>;
        using size_type = typename allocator_traits<alloc>::size_type;
        using difference_type = typename allocator_traits<alloc>::difference_type;

        static constexpr size_type k_bits_per_word = 64u;

        class reference
        {
            friend class vector;

            word_type* word_ = nullptr;
            word_type mask_ = 0ull;

            constexpr reference(word_type* w, word_type m) noexcept
                : word_(w)
                , mask_(m)
            {
            }

        public:
            constexpr reference(const reference&) noexcept = default;

            constexpr operator bool() const noexcept
            {
                return (*word_ & mask_) != 0ull;
            }

            constexpr reference& operator=(bool x) noexcept
            {
                if (x)
                {
                    *word_ |= mask_;
                }
                else
                {
                    *word_ &= ~mask_;
                }
                return *this;
            }

            constexpr reference& operator=(const reference& x) noexcept
            {
                return *this = static_cast<bool>(x);
            }

            constexpr void flip() noexcept
            {
                *word_ ^= mask_;
            }

            [[nodiscard]] constexpr bool operator==(const reference& x) const noexcept
            {
                return static_cast<bool>(*this) == static_cast<bool>(x);
            }
        };

        using const_reference = bool;
        using pointer = reference*;
        using const_pointer = const bool*;

        class const_iterator;

        class iterator
        {
            friend class vector;
            friend class const_iterator;

            word_type* words_ = nullptr;
            size_type bit_ = 0u;

            constexpr iterator(word_type* w, size_type b) noexcept
                : words_(w)
                , bit_(b)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = bool;
            using difference_type = ptrdiff_t;
            using pointer = void;
            using reference = vector::reference;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return reference(
                    words_ + (bit_ / k_bits_per_word),
                    1ull << (bit_ % k_bits_per_word)
                );
            }

            [[nodiscard]] constexpr reference operator[](difference_type n) const noexcept
            {
                return *(*this + n);
            }

            constexpr iterator& operator++() noexcept
            {
                ++bit_;
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                ++bit_;
                return tmp;
            }

            constexpr iterator& operator--() noexcept
            {
                --bit_;
                return *this;
            }

            constexpr iterator operator--(int) noexcept
            {
                iterator tmp(*this);
                --bit_;
                return tmp;
            }

            constexpr iterator& operator+=(difference_type n) noexcept
            {
                bit_ = static_cast<size_type>(static_cast<difference_type>(bit_) + n);
                return *this;
            }

            constexpr iterator& operator-=(difference_type n) noexcept
            {
                bit_ = static_cast<size_type>(static_cast<difference_type>(bit_) - n);
                return *this;
            }

            [[nodiscard]] friend constexpr iterator operator+(
                iterator it,
                difference_type n
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr iterator operator+(
                difference_type n,
                iterator it
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr iterator operator-(
                iterator it,
                difference_type n
            ) noexcept
            {
                it -= n;
                return it;
            }

            [[nodiscard]] friend constexpr difference_type operator-(
                const iterator& a,
                const iterator& b
            ) noexcept
            {
                return static_cast<difference_type>(a.bit_) - static_cast<difference_type>(b.bit_);
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return bit_ == o.bit_;
            }

            [[nodiscard]] constexpr auto operator<=>(const iterator& o) const noexcept
            {
                return bit_ <=> o.bit_;
            }
        };

        class const_iterator
        {
            friend class vector;

            const word_type* words_ = nullptr;
            size_type bit_ = 0u;

            constexpr const_iterator(const word_type* w, size_type b) noexcept
                : words_(w)
                , bit_(b)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = bool;
            using difference_type = ptrdiff_t;
            using pointer = void;
            using reference = bool;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : words_(it.words_)
                , bit_(it.bit_)
            {
            }

            [[nodiscard]] constexpr bool operator*() const noexcept
            {
                return ((words_[bit_ / k_bits_per_word] >> (bit_ % k_bits_per_word)) & 1ull)
                       != 0ull;
            }

            [[nodiscard]] constexpr bool operator[](difference_type n) const noexcept
            {
                return *(*this + n);
            }

            constexpr const_iterator& operator++() noexcept
            {
                ++bit_;
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                ++bit_;
                return tmp;
            }

            constexpr const_iterator& operator--() noexcept
            {
                --bit_;
                return *this;
            }

            constexpr const_iterator operator--(int) noexcept
            {
                const_iterator tmp(*this);
                --bit_;
                return tmp;
            }

            constexpr const_iterator& operator+=(difference_type n) noexcept
            {
                bit_ = static_cast<size_type>(static_cast<difference_type>(bit_) + n);
                return *this;
            }

            constexpr const_iterator& operator-=(difference_type n) noexcept
            {
                bit_ = static_cast<size_type>(static_cast<difference_type>(bit_) - n);
                return *this;
            }

            [[nodiscard]] friend constexpr const_iterator operator+(
                const_iterator it,
                difference_type n
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr const_iterator operator+(
                difference_type n,
                const_iterator it
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr const_iterator operator-(
                const_iterator it,
                difference_type n
            ) noexcept
            {
                it -= n;
                return it;
            }

            [[nodiscard]] friend constexpr difference_type operator-(
                const const_iterator& a,
                const const_iterator& b
            ) noexcept
            {
                return static_cast<difference_type>(a.bit_) - static_cast<difference_type>(b.bit_);
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return bit_ == o.bit_;
            }

            [[nodiscard]] constexpr auto operator<=>(const const_iterator& o) const noexcept
            {
                return bit_ <=> o.bit_;
            }
        };

        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        word_type* words_ = nullptr;
        size_type bit_size_ = 0u;
        size_type word_cap_ = 0u;
        [[no_unique_address]] word_alloc alloc_;

        [[nodiscard]] static constexpr size_type words_for(size_type bits) noexcept
        {
            return (bits + k_bits_per_word - 1u) / k_bits_per_word;
        }

        constexpr void release_storage() noexcept
        {
            if (words_ != nullptr)
            {
                word_traits::deallocate(alloc_, words_, word_cap_);
                words_ = nullptr;
                bit_size_ = 0u;
                word_cap_ = 0u;
            }
        }

        constexpr void reallocate_words(size_type new_wcap)
        {
            word_type* nw = word_traits::allocate(alloc_, new_wcap);
            for (size_type i = 0u; i < new_wcap; ++i)
            {
                nw[i] = 0ull;
            }
            size_type used_w = words_for(bit_size_);
            for (size_type i = 0u; i < used_w; ++i)
            {
                nw[i] = words_[i];
            }
            if (words_ != nullptr)
            {
                word_traits::deallocate(alloc_, words_, word_cap_);
            }
            words_ = nw;
            word_cap_ = new_wcap;
        }

        constexpr void ensure_bits(size_type min_bits)
        {
            size_type req_w = words_for(min_bits);
            if (req_w <= word_cap_)
            {
                return;
            }
            size_type nw = word_cap_ == 0u ? 1u : word_cap_ * 2u;
            if (nw < req_w)
            {
                nw = req_w;
            }
            reallocate_words(nw);
        }

    public:
        constexpr vector() noexcept(noexcept(alloc()))
            : alloc_()
        {
        }

        constexpr explicit vector(const alloc& a) noexcept
            : alloc_(a)
        {
        }

        constexpr explicit vector(size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(count, false);
        }

        constexpr vector(size_type count, bool value, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr vector(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(first, last);
        }

        constexpr vector(initializer_list<bool> il, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(il.begin(), il.end());
        }

        constexpr vector(const vector& other)
            : alloc_(word_traits::select_on_container_copy_construction(other.alloc_))
        {
            assign(other.begin(), other.end());
        }

        constexpr vector(const vector& other, const alloc& a)
            : alloc_(a)
        {
            assign(other.begin(), other.end());
        }

        constexpr vector(vector&& other) noexcept
            : words_(other.words_)
            , bit_size_(other.bit_size_)
            , word_cap_(other.word_cap_)
            , alloc_(std::move(other.alloc_))
        {
            other.words_ = nullptr;
            other.bit_size_ = 0u;
            other.word_cap_ = 0u;
        }

        constexpr ~vector()
        {
            release_storage();
        }

        constexpr vector& operator=(const vector& other)
        {
            if (this != &other)
            {
                if constexpr (word_traits::propagate_on_container_copy_assignment::value)
                {
                    if (alloc_ != other.alloc_)
                    {
                        release_storage();
                        alloc_ = other.alloc_;
                    }
                }
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr vector& operator=(vector&& other) noexcept(
            word_traits::propagate_on_container_move_assignment::value
            || word_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                if constexpr (word_traits::propagate_on_container_move_assignment::value)
                {
                    release_storage();
                    alloc_ = std::move(other.alloc_);
                    words_ = other.words_;
                    bit_size_ = other.bit_size_;
                    word_cap_ = other.word_cap_;
                    other.words_ = nullptr;
                    other.bit_size_ = 0u;
                    other.word_cap_ = 0u;
                }
                else if (alloc_ == other.alloc_)
                {
                    release_storage();
                    words_ = other.words_;
                    bit_size_ = other.bit_size_;
                    word_cap_ = other.word_cap_;
                    other.words_ = nullptr;
                    other.bit_size_ = 0u;
                    other.word_cap_ = 0u;
                }
                else
                {
                    assign(other.begin(), other.end());
                }
            }
            return *this;
        }

        constexpr void assign(size_type count, bool value)
        {
            ensure_bits(count);
            bit_size_ = count;
            size_type wc = words_for(count);
            word_type fill_w = value ? ~0ull : 0ull;
            for (size_type i = 0u; i < wc; ++i)
            {
                words_[i] = fill_w;
            }
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            clear();
            for (; first != last; ++first)
            {
                push_back(static_cast<bool>(*first));
            }
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(alloc_);
        }

        [[nodiscard]] constexpr reference operator[](size_type pos) noexcept
        {
            return reference(
                words_ + (pos / k_bits_per_word),
                1ull << (pos % k_bits_per_word)
            );
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return ((words_[pos / k_bits_per_word] >> (pos % k_bits_per_word)) & 1ull) != 0ull;
        }

        [[nodiscard]] constexpr reference at(size_type pos)
        {
            if (pos >= bit_size_)
            {
                throw out_of_range("vector<bool>::at");
            }
            return (*this)[pos];
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= bit_size_)
            {
                throw out_of_range("vector<bool>::at");
            }
            return (*this)[pos];
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return (*this)[0u];
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return (*this)[0u];
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return (*this)[bit_size_ - 1u];
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return (*this)[bit_size_ - 1u];
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(words_, 0u);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(words_, 0u);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(words_, 0u);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(words_, bit_size_);
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(words_, bit_size_);
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return const_iterator(words_, bit_size_);
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return bit_size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return bit_size_;
        }

        [[nodiscard]] constexpr size_type capacity() const noexcept
        {
            return word_cap_ * k_bits_per_word;
        }

        constexpr void reserve(size_type new_cap)
        {
            ensure_bits(new_cap);
        }

        constexpr void clear() noexcept
        {
            bit_size_ = 0u;
        }

        constexpr void push_back(bool v)
        {
            ensure_bits(bit_size_ + 1u);
            size_type idx = bit_size_;
            ++bit_size_;
            (*this)[idx] = v;
        }

        constexpr void emplace_back(bool v = false)
        {
            push_back(v);
        }

        constexpr void pop_back() noexcept
        {
            if (bit_size_ > 0u)
            {
                --bit_size_;
            }
        }

        constexpr void resize(size_type count, bool value = false)
        {
            if (count > bit_size_)
            {
                ensure_bits(count);
                for (size_type i = bit_size_; i < count; ++i)
                {
                    (*this)[i] = value;
                }
            }
            bit_size_ = count;
        }

        constexpr void flip() noexcept
        {
            size_type wc = words_for(bit_size_);
            for (size_type i = 0u; i < wc; ++i)
            {
                words_[i] = ~words_[i];
            }
        }

        constexpr iterator insert(const_iterator pos, bool value)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            ensure_bits(bit_size_ + 1u);
            ++bit_size_;
            for (size_type i = bit_size_ - 1u; i > idx; --i)
            {
                (*this)[i] = static_cast<bool>((*this)[i - 1u]);
            }
            (*this)[idx] = value;
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            for (size_type i = idx + 1u; i < bit_size_; ++i)
            {
                (*this)[i - 1u] = static_cast<bool>((*this)[i]);
            }
            --bit_size_;
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            size_type idx = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            if (cnt != 0u)
            {
                for (size_type i = idx + cnt; i < bit_size_; ++i)
                {
                    (*this)[i - cnt] = static_cast<bool>((*this)[i]);
                }
                bit_size_ -= cnt;
            }
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr void swap(vector& other) noexcept(
            word_traits::propagate_on_container_swap::value
            || word_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (word_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(words_, other.words_);
            std::swap(bit_size_, other.bit_size_);
            std::swap(word_cap_, other.word_cap_);
        }

        static constexpr void swap(reference x, reference y) noexcept
        {
            bool t = static_cast<bool>(x);
            x = static_cast<bool>(y);
            y = t;
        }
    };

    // -------------------------------------------------------------------------
    // std::inplace_vector<t, n> (C++26 P0843R14 + P3981R2)
    // -------------------------------------------------------------------------

    template <class t, size_t n>
    class inplace_vector
    {
        using size_field_t = luna::seq_detail::smallest_size_t<n>;

        union slot_u
        {
            unsigned char uninit;
            t val;

            constexpr slot_u() noexcept
                : uninit(0u)
            {
            }

            constexpr ~slot_u()
            {
            }
        };

        slot_u slots_[n];
        size_field_t size_ = 0u;

        [[nodiscard]] constexpr t* ptr_at(size_t i) noexcept
        {
            return addressof(slots_[i].val);
        }

        [[nodiscard]] constexpr const t* ptr_at(size_t i) const noexcept
        {
            return addressof(slots_[i].val);
        }

    public:
        using value_type = t;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = value_type*;
        using const_pointer = const value_type*;
        using iterator = pointer;
        using const_iterator = const_pointer;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        constexpr inplace_vector() noexcept = default;

        constexpr explicit inplace_vector(size_type count)
        {
            if (count > n)
            {
                throw bad_alloc();
            }
            for (size_type i = 0u; i < count; ++i)
            {
                construct_at(ptr_at(i));
                ++size_;
            }
        }

        constexpr inplace_vector(size_type count, const t& value)
        {
            if (count > n)
            {
                throw bad_alloc();
            }
            for (size_type i = 0u; i < count; ++i)
            {
                construct_at(ptr_at(i), value);
                ++size_;
            }
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr inplace_vector(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace_back(*first);
            }
        }

        constexpr inplace_vector(initializer_list<t> il)
        {
            if (il.size() > n)
            {
                throw bad_alloc();
            }
            for (const t& v : il)
            {
                unchecked_emplace_back(v);
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr inplace_vector(from_range_t, r&& rg)
        {
            append_range(std::forward<r>(rg));
        }

        constexpr inplace_vector(const inplace_vector& other)
        {
            for (size_type i = 0u; i < other.size(); ++i)
            {
                unchecked_emplace_back(other[i]);
            }
        }

        constexpr inplace_vector(inplace_vector&& other) noexcept(
            is_nothrow_move_constructible_v<t>
        )
        {
            for (size_type i = 0u; i < other.size(); ++i)
            {
                unchecked_emplace_back(std::move(other[i]));
            }
        }

        constexpr ~inplace_vector()
            requires is_trivially_destructible_v<t>
        = default;

        constexpr ~inplace_vector()
        {
            clear();
        }

        constexpr inplace_vector& operator=(const inplace_vector& other)
        {
            if (this != &other)
            {
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr inplace_vector& operator=(inplace_vector&& other) noexcept(
            is_nothrow_move_constructible_v<t> && is_nothrow_move_assignable_v<t>
        )
        {
            if (this != &other)
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
            return *this;
        }

        constexpr inplace_vector& operator=(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            if (count > n)
            {
                throw bad_alloc();
            }
            clear();
            for (size_type i = 0u; i < count; ++i)
            {
                unchecked_emplace_back(value);
            }
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            clear();
            for (; first != last; ++first)
            {
                emplace_back(*first);
            }
        }

        constexpr void assign(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void assign_range(r&& rg)
        {
            clear();
            append_range(std::forward<r>(rg));
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return ptr_at(0u);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return ptr_at(0u);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return ptr_at(0u);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return ptr_at(static_cast<size_type>(size_));
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return ptr_at(static_cast<size_type>(size_));
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return ptr_at(static_cast<size_type>(size_));
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return static_cast<size_type>(size_);
        }

        [[nodiscard]] static constexpr size_type max_size() noexcept
        {
            return n;
        }

        [[nodiscard]] static constexpr size_type capacity() noexcept
        {
            return n;
        }

        static constexpr void reserve(size_type new_cap)
        {
            if (new_cap > n)
            {
                throw bad_alloc();
            }
        }

        static constexpr void shrink_to_fit() noexcept
        {
        }

        [[nodiscard]] constexpr reference operator[](size_type pos) noexcept
        {
            return *ptr_at(pos);
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return *ptr_at(pos);
        }

        [[nodiscard]] constexpr reference at(size_type pos)
        {
            if (pos >= static_cast<size_type>(size_))
            {
                throw out_of_range("inplace_vector::at");
            }
            return *ptr_at(pos);
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= static_cast<size_type>(size_))
            {
                throw out_of_range("inplace_vector::at");
            }
            return *ptr_at(pos);
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return *ptr_at(0u);
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return *ptr_at(0u);
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return *ptr_at(static_cast<size_type>(size_) - 1u);
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return *ptr_at(static_cast<size_type>(size_) - 1u);
        }

        [[nodiscard]] constexpr pointer data() noexcept
        {
            return ptr_at(0u);
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return ptr_at(0u);
        }

        constexpr void clear() noexcept
        {
            for (size_type i = static_cast<size_type>(size_); i > 0u; --i)
            {
                destroy_at(ptr_at(i - 1u));
            }
            size_ = 0u;
        }

        template <class... args>
        constexpr reference unchecked_emplace_back(args&&... a)
        {
            t* p = std::construct_at(ptr_at(static_cast<size_type>(size_)), std::forward<args>(a)...);
            ++size_;
            return *p;
        }

        constexpr reference unchecked_push_back(const t& value)
        {
            return unchecked_emplace_back(value);
        }

        constexpr reference unchecked_push_back(t&& value)
        {
            return unchecked_emplace_back(std::move(value));
        }

        template <class... args>
        constexpr optional<reference> try_emplace_back(args&&... a)
        {
            if (static_cast<size_type>(size_) >= n)
            {
                return optional<reference>();
            }
            return optional<reference>(unchecked_emplace_back(std::forward<args>(a)...));
        }

        constexpr optional<reference> try_push_back(const t& value)
        {
            return try_emplace_back(value);
        }

        constexpr optional<reference> try_push_back(t&& value)
        {
            return try_emplace_back(std::move(value));
        }

        template <class... args>
        constexpr reference emplace_back(args&&... a)
        {
            if (static_cast<size_type>(size_) >= n)
            {
                throw bad_alloc();
            }
            return unchecked_emplace_back(std::forward<args>(a)...);
        }

        constexpr reference push_back(const t& value)
        {
            return emplace_back(value);
        }

        constexpr reference push_back(t&& value)
        {
            return emplace_back(std::move(value));
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr ranges::borrowed_iterator_t<r> try_append_range(r&& rg)
        {
            auto it = ranges::begin(rg);
            auto last = ranges::end(rg);
            while (it != last && static_cast<size_type>(size_) < n)
            {
                unchecked_emplace_back(*it);
                ++it;
            }
            return it;
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void append_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace_back(std::forward<decltype(v)>(v));
            }
        }

        constexpr void pop_back() noexcept
        {
            if (size_ > 0u)
            {
                --size_;
                destroy_at(ptr_at(static_cast<size_type>(size_)));
            }
        }

        constexpr void resize(size_type count)
        {
            if (count > n)
            {
                throw bad_alloc();
            }
            while (static_cast<size_type>(size_) > count)
            {
                pop_back();
            }
            while (static_cast<size_type>(size_) < count)
            {
                unchecked_emplace_back();
            }
        }

        constexpr void resize(size_type count, const value_type& value)
        {
            if (count > n)
            {
                throw bad_alloc();
            }
            while (static_cast<size_type>(size_) > count)
            {
                pop_back();
            }
            while (static_cast<size_type>(size_) < count)
            {
                unchecked_emplace_back(value);
            }
        }

        template <class... args>
        constexpr iterator emplace(const_iterator pos, args&&... a)
        {
            if (static_cast<size_type>(size_) >= n)
            {
                throw bad_alloc();
            }
            size_type idx = static_cast<size_type>(pos - cbegin());
            if (idx == static_cast<size_type>(size_))
            {
                unchecked_emplace_back(std::forward<args>(a)...);
                return ptr_at(idx);
            }
            t staged(std::forward<args>(a)...);
            unchecked_emplace_back(std::move(back()));
            for (size_type i = static_cast<size_type>(size_) - 2u; i > idx; --i)
            {
                (*this)[i] = std::move((*this)[i - 1u]);
            }
            (*this)[idx] = std::move(staged);
            return ptr_at(idx);
        }

        constexpr iterator insert(const_iterator pos, const t& value)
        {
            return emplace(pos, value);
        }

        constexpr iterator insert(const_iterator pos, t&& value)
        {
            return emplace(pos, std::move(value));
        }

        constexpr iterator insert(const_iterator pos, size_type count, const t& value)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            size_type cur = static_cast<size_type>(size_);
            if (count > n - cur)
            {
                throw bad_alloc();
            }
            if (count == 0u)
            {
                return ptr_at(idx);
            }
            t staged(value);
            for (size_type i = 0u; i < count; ++i)
            {
                unchecked_emplace_back(staged);
            }
            size_type tail = cur - idx;
            for (size_type i = 0u; i < tail; ++i)
            {
                (*this)[cur + count - 1u - i] = std::move((*this)[cur - 1u - i]);
            }
            for (size_type i = 0u; i < count; ++i)
            {
                (*this)[idx + i] = staged;
            }
            return ptr_at(idx);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert(const_iterator pos, input_it first, input_it last)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            size_type cur = static_cast<size_type>(size_);
            size_type added = 0u;
            for (; first != last; ++first)
            {
                emplace_back(*first);
                ++added;
            }
            if (added != 0u && idx < cur)
            {
                rotate(ptr_at(idx), ptr_at(cur), ptr_at(cur + added));
            }
            return ptr_at(idx);
        }

        constexpr iterator insert(const_iterator pos, initializer_list<t> il)
        {
            return insert(pos, il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr iterator insert_range(const_iterator pos, r&& rg)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            size_type cur = static_cast<size_type>(size_);
            append_range(std::forward<r>(rg));
            size_type next = static_cast<size_type>(size_);
            if (next > cur && idx < cur)
            {
                rotate(ptr_at(idx), ptr_at(cur), ptr_at(next));
            }
            return ptr_at(idx);
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            size_type cur = static_cast<size_type>(size_);
            for (size_type i = idx + 1u; i < cur; ++i)
            {
                (*this)[i - 1u] = std::move((*this)[i]);
            }
            pop_back();
            return ptr_at(idx);
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            size_type idx = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            if (cnt != 0u)
            {
                size_type cur = static_cast<size_type>(size_);
                for (size_type i = idx + cnt; i < cur; ++i)
                {
                    (*this)[i - cnt] = std::move((*this)[i]);
                }
                for (size_type i = 0u; i < cnt; ++i)
                {
                    pop_back();
                }
            }
            return ptr_at(idx);
        }

        constexpr void swap(inplace_vector& other) noexcept(
            is_nothrow_swappable_v<t> && is_nothrow_move_constructible_v<t>
        )
        {
            if (this == &other)
            {
                return;
            }
            size_type min_sz = size() < other.size() ? size() : other.size();
            for (size_type i = 0u; i < min_sz; ++i)
            {
                std::swap((*this)[i], other[i]);
            }
            if (size() > other.size())
            {
                size_type old_sz = size();
                for (size_type i = min_sz; i < old_sz; ++i)
                {
                    other.unchecked_emplace_back(std::move((*this)[i]));
                }
                while (size() > min_sz)
                {
                    pop_back();
                }
            }
            else if (other.size() > size())
            {
                size_type old_o = other.size();
                for (size_type i = min_sz; i < old_o; ++i)
                {
                    unchecked_emplace_back(std::move(other[i]));
                }
                while (other.size() > min_sz)
                {
                    other.pop_back();
                }
            }
        }
    };

    template <class t>
    class inplace_vector<t, 0u>
    {
    public:
        using value_type = t;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = value_type*;
        using const_pointer = const value_type*;
        using iterator = pointer;
        using const_iterator = const_pointer;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

        constexpr inplace_vector() noexcept = default;

        constexpr explicit inplace_vector(size_type count)
        {
            if (count != 0u)
            {
                throw bad_alloc();
            }
        }

        constexpr inplace_vector(size_type count, const t&)
        {
            if (count != 0u)
            {
                throw bad_alloc();
            }
        }

        constexpr inplace_vector(initializer_list<t> il)
        {
            if (il.size() != 0u)
            {
                throw bad_alloc();
            }
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return true;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return 0u;
        }

        [[nodiscard]] static constexpr size_type max_size() noexcept
        {
            return 0u;
        }

        [[nodiscard]] static constexpr size_type capacity() noexcept
        {
            return 0u;
        }

        static constexpr void reserve(size_type new_cap)
        {
            if (new_cap != 0u)
            {
                throw bad_alloc();
            }
        }

        [[nodiscard]] constexpr pointer data() noexcept
        {
            return nullptr;
        }

        [[nodiscard]] constexpr const_pointer data() const noexcept
        {
            return nullptr;
        }

        constexpr void clear() noexcept
        {
        }

        template <class... args>
        constexpr optional<reference> try_emplace_back(args&&...) noexcept
        {
            return optional<reference>();
        }

        constexpr optional<reference> try_push_back(const t&) noexcept
        {
            return optional<reference>();
        }

        constexpr optional<reference> try_push_back(t&&) noexcept
        {
            return optional<reference>();
        }

        template <class... args>
        constexpr reference emplace_back(args&&...)
        {
            throw bad_alloc();
        }

        constexpr reference push_back(const t&)
        {
            throw bad_alloc();
        }

        constexpr reference push_back(t&&)
        {
            throw bad_alloc();
        }

        constexpr void resize(size_type count)
        {
            if (count != 0u)
            {
                throw bad_alloc();
            }
        }

        constexpr void swap(inplace_vector&) noexcept
        {
        }
    };

    template <class t, size_t n>
    [[nodiscard]] constexpr bool operator==(
        const inplace_vector<t, n>& lhs,
        const inplace_vector<t, n>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, size_t n>
    [[nodiscard]] constexpr auto operator<=>(
        const inplace_vector<t, n>& lhs,
        const inplace_vector<t, n>& rhs
    )
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, size_t n>
    constexpr void swap(inplace_vector<t, n>& lhs, inplace_vector<t, n>& rhs) noexcept(
        noexcept(lhs.swap(rhs))
    )
    {
        lhs.swap(rhs);
    }

    template <class t, size_t n, class u>
    constexpr size_t erase(inplace_vector<t, n>& c, const u& value)
    {
        auto it = remove(c.begin(), c.end(), value);
        auto r = static_cast<size_t>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    template <class t, size_t n, class pred>
    constexpr size_t erase_if(inplace_vector<t, n>& c, pred p)
    {
        auto it = remove_if(c.begin(), c.end(), p);
        auto r = static_cast<size_t>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    // -------------------------------------------------------------------------
    // std::deque<t, alloc> (chunked block map for end-stability)
    // -------------------------------------------------------------------------

    template <class t, class alloc = allocator<t>>
    class deque
    {
        static_assert(
            is_same_v<t, typename allocator_traits<alloc>::value_type>,
            "std::deque allocator::value_type must match T"
        );

    public:
        using value_type = t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        static constexpr size_type k_block_sz = sizeof(t) < 512u ? (512u / sizeof(t)) : 1u;

        using map_alloc = typename alloc_traits::template rebind_alloc<pointer>;
        using map_traits = allocator_traits<map_alloc>;

        pointer* map_ = nullptr;
        size_type map_cap_ = 0u;
        size_type start_off_ = 0u;
        size_type size_ = 0u;
        [[no_unique_address]] alloc alloc_;

    public:
        class const_iterator;

        class iterator
        {
            friend class deque;
            friend class const_iterator;

            pointer* map_ = nullptr;
            size_type idx_ = 0u;

            constexpr iterator(pointer* m, size_type i) noexcept
                : map_(m)
                , idx_(i)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = t;
            using difference_type = deque::difference_type;
            using pointer = deque::pointer;
            using reference = t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return map_[idx_ / k_block_sz][idx_ % k_block_sz];
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(operator*());
            }

            [[nodiscard]] constexpr reference operator[](difference_type n) const noexcept
            {
                return *(*this + n);
            }

            constexpr iterator& operator++() noexcept
            {
                ++idx_;
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                ++idx_;
                return tmp;
            }

            constexpr iterator& operator--() noexcept
            {
                --idx_;
                return *this;
            }

            constexpr iterator operator--(int) noexcept
            {
                iterator tmp(*this);
                --idx_;
                return tmp;
            }

            constexpr iterator& operator+=(difference_type n) noexcept
            {
                idx_ = static_cast<size_type>(static_cast<difference_type>(idx_) + n);
                return *this;
            }

            constexpr iterator& operator-=(difference_type n) noexcept
            {
                idx_ = static_cast<size_type>(static_cast<difference_type>(idx_) - n);
                return *this;
            }

            [[nodiscard]] friend constexpr iterator operator+(
                iterator it,
                difference_type n
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr iterator operator+(
                difference_type n,
                iterator it
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr iterator operator-(
                iterator it,
                difference_type n
            ) noexcept
            {
                it -= n;
                return it;
            }

            [[nodiscard]] friend constexpr difference_type operator-(
                const iterator& a,
                const iterator& b
            ) noexcept
            {
                return static_cast<difference_type>(a.idx_) - static_cast<difference_type>(b.idx_);
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return idx_ == o.idx_;
            }

            [[nodiscard]] constexpr auto operator<=>(const iterator& o) const noexcept
            {
                return idx_ <=> o.idx_;
            }
        };

        class const_iterator
        {
            friend class deque;

            const pointer* map_ = nullptr;
            size_type idx_ = 0u;

            constexpr const_iterator(const pointer* m, size_type i) noexcept
                : map_(m)
                , idx_(i)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = t;
            using difference_type = deque::difference_type;
            using pointer = deque::const_pointer;
            using reference = const t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : map_(it.map_)
                , idx_(it.idx_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return map_[idx_ / k_block_sz][idx_ % k_block_sz];
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(operator*());
            }

            [[nodiscard]] constexpr reference operator[](difference_type n) const noexcept
            {
                return *(*this + n);
            }

            constexpr const_iterator& operator++() noexcept
            {
                ++idx_;
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                ++idx_;
                return tmp;
            }

            constexpr const_iterator& operator--() noexcept
            {
                --idx_;
                return *this;
            }

            constexpr const_iterator operator--(int) noexcept
            {
                const_iterator tmp(*this);
                --idx_;
                return tmp;
            }

            constexpr const_iterator& operator+=(difference_type n) noexcept
            {
                idx_ = static_cast<size_type>(static_cast<difference_type>(idx_) + n);
                return *this;
            }

            constexpr const_iterator& operator-=(difference_type n) noexcept
            {
                idx_ = static_cast<size_type>(static_cast<difference_type>(idx_) - n);
                return *this;
            }

            [[nodiscard]] friend constexpr const_iterator operator+(
                const_iterator it,
                difference_type n
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr const_iterator operator+(
                difference_type n,
                const_iterator it
            ) noexcept
            {
                it += n;
                return it;
            }

            [[nodiscard]] friend constexpr const_iterator operator-(
                const_iterator it,
                difference_type n
            ) noexcept
            {
                it -= n;
                return it;
            }

            [[nodiscard]] friend constexpr difference_type operator-(
                const const_iterator& a,
                const const_iterator& b
            ) noexcept
            {
                return static_cast<difference_type>(a.idx_) - static_cast<difference_type>(b.idx_);
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return idx_ == o.idx_;
            }

            [[nodiscard]] constexpr auto operator<=>(const const_iterator& o) const noexcept
            {
                return idx_ <=> o.idx_;
            }
        };

        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        [[nodiscard]] constexpr reference elem_at(size_type logical) noexcept
        {
            size_type phys = start_off_ + logical;
            return map_[phys / k_block_sz][phys % k_block_sz];
        }

        [[nodiscard]] constexpr const_reference elem_at(size_type logical) const noexcept
        {
            size_type phys = start_off_ + logical;
            return map_[phys / k_block_sz][phys % k_block_sz];
        }

        constexpr void release_all() noexcept
        {
            clear();
            if (map_ != nullptr)
            {
                for (size_type i = 0u; i < map_cap_; ++i)
                {
                    if (map_[i] != nullptr)
                    {
                        alloc_traits::deallocate(alloc_, map_[i], k_block_sz);
                    }
                }
                map_alloc ma(alloc_);
                map_traits::deallocate(ma, map_, map_cap_);
                map_ = nullptr;
                map_cap_ = 0u;
                start_off_ = 0u;
            }
        }

        constexpr void init_empty_map()
        {
            map_alloc ma(alloc_);
            size_type init_mcap = 8u;
            pointer* m = map_traits::allocate(ma, init_mcap);
            for (size_type i = 0u; i < init_mcap; ++i)
            {
                m[i] = nullptr;
            }
            pointer blk = nullptr;
            try
            {
                blk = alloc_traits::allocate(alloc_, k_block_sz);
            }
            catch (...)
            {
                map_traits::deallocate(ma, m, init_mcap);
                throw;
            }
            size_type mid = init_mcap / 2u;
            m[mid] = blk;
            map_ = m;
            map_cap_ = init_mcap;
            start_off_ = mid * k_block_sz + (k_block_sz / 2u);
        }

        constexpr void grow_map(bool at_front)
        {
            size_type new_mcap = map_cap_ == 0u ? 8u : map_cap_ * 2u;
            map_alloc ma(alloc_);
            pointer* nm = map_traits::allocate(ma, new_mcap);
            for (size_type i = 0u; i < new_mcap; ++i)
            {
                nm[i] = nullptr;
            }
            size_type shift_blocks = at_front ? (new_mcap - map_cap_) / 2u + 1u
                                              : (new_mcap - map_cap_) / 2u;
            if (shift_blocks + map_cap_ > new_mcap)
            {
                shift_blocks = new_mcap - map_cap_;
            }
            for (size_type i = 0u; i < map_cap_; ++i)
            {
                nm[shift_blocks + i] = map_[i];
            }
            map_traits::deallocate(ma, map_, map_cap_);
            map_ = nm;
            map_cap_ = new_mcap;
            start_off_ += shift_blocks * k_block_sz;
        }

        constexpr void ensure_back_slot()
        {
            if (map_ == nullptr)
            {
                init_empty_map();
            }
            size_type back_phys = start_off_ + size_;
            size_type blk = back_phys / k_block_sz;
            if (blk >= map_cap_)
            {
                grow_map(false);
                back_phys = start_off_ + size_;
                blk = back_phys / k_block_sz;
            }
            if (map_[blk] == nullptr)
            {
                map_[blk] = alloc_traits::allocate(alloc_, k_block_sz);
            }
        }

        constexpr void ensure_front_slot()
        {
            if (map_ == nullptr)
            {
                init_empty_map();
            }
            if (start_off_ == 0u)
            {
                grow_map(true);
            }
            size_type prev_phys = start_off_ - 1u;
            size_type blk = prev_phys / k_block_sz;
            if (map_[blk] == nullptr)
            {
                map_[blk] = alloc_traits::allocate(alloc_, k_block_sz);
            }
        }

    public:
        constexpr deque() noexcept(noexcept(alloc()))
            : alloc_()
        {
        }

        constexpr explicit deque(const alloc& a) noexcept
            : alloc_(a)
        {
        }

        constexpr explicit deque(size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            resize(count);
        }

        constexpr deque(size_type count, const t& value, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr deque(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(first, last);
        }

        constexpr deque(initializer_list<t> il, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(il.begin(), il.end());
        }

        constexpr deque(const deque& other)
            : alloc_(alloc_traits::select_on_container_copy_construction(other.alloc_))
        {
            assign(other.begin(), other.end());
        }

        constexpr deque(const deque& other, const alloc& a)
            : alloc_(a)
        {
            assign(other.begin(), other.end());
        }

        constexpr deque(deque&& other) noexcept
            : map_(other.map_)
            , map_cap_(other.map_cap_)
            , start_off_(other.start_off_)
            , size_(other.size_)
            , alloc_(std::move(other.alloc_))
        {
            other.map_ = nullptr;
            other.map_cap_ = 0u;
            other.start_off_ = 0u;
            other.size_ = 0u;
        }

        constexpr deque(deque&& other, const alloc& a)
            : alloc_(a)
        {
            if (alloc_ == other.alloc_)
            {
                map_ = other.map_;
                map_cap_ = other.map_cap_;
                start_off_ = other.start_off_;
                size_ = other.size_;
                other.map_ = nullptr;
                other.map_cap_ = 0u;
                other.start_off_ = 0u;
                other.size_ = 0u;
            }
            else
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr deque(from_range_t, r&& rg, const alloc& a = alloc())
            : alloc_(a)
        {
            assign_range(std::forward<r>(rg));
        }

        constexpr ~deque()
        {
            release_all();
        }

        constexpr deque& operator=(const deque& other)
        {
            if (this != &other)
            {
                if constexpr (alloc_traits::propagate_on_container_copy_assignment::value)
                {
                    if (alloc_ != other.alloc_)
                    {
                        release_all();
                        alloc_ = other.alloc_;
                    }
                }
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr deque& operator=(deque&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                if constexpr (alloc_traits::propagate_on_container_move_assignment::value)
                {
                    release_all();
                    alloc_ = std::move(other.alloc_);
                    map_ = other.map_;
                    map_cap_ = other.map_cap_;
                    start_off_ = other.start_off_;
                    size_ = other.size_;
                    other.map_ = nullptr;
                    other.map_cap_ = 0u;
                    other.start_off_ = 0u;
                    other.size_ = 0u;
                }
                else if (alloc_ == other.alloc_)
                {
                    release_all();
                    map_ = other.map_;
                    map_cap_ = other.map_cap_;
                    start_off_ = other.start_off_;
                    size_ = other.size_;
                    other.map_ = nullptr;
                    other.map_cap_ = 0u;
                    other.start_off_ = 0u;
                    other.size_ = 0u;
                }
                else
                {
                    assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
                }
            }
            return *this;
        }

        constexpr deque& operator=(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            deque fresh(alloc_);
            for (size_type i = 0u; i < count; ++i)
            {
                fresh.push_back(value);
            }
            swap_storage(fresh);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            deque fresh(alloc_);
            for (; first != last; ++first)
            {
                fresh.push_back(*first);
            }
            swap_storage(fresh);
        }

        constexpr void assign(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void assign_range(r&& rg)
        {
            deque fresh(alloc_);
            for (auto&& val : rg)
            {
                fresh.emplace_back(std::forward<decltype(val)>(val));
            }
            swap_storage(fresh);
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return alloc_;
        }

        [[nodiscard]] constexpr reference at(size_type pos)
        {
            if (pos >= size_)
            {
                throw out_of_range("deque::at");
            }
            return elem_at(pos);
        }

        [[nodiscard]] constexpr const_reference at(size_type pos) const
        {
            if (pos >= size_)
            {
                throw out_of_range("deque::at");
            }
            return elem_at(pos);
        }

        [[nodiscard]] constexpr reference operator[](size_type pos) noexcept
        {
            return elem_at(pos);
        }

        [[nodiscard]] constexpr const_reference operator[](size_type pos) const noexcept
        {
            return elem_at(pos);
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return elem_at(0u);
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return elem_at(0u);
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return elem_at(size_ - 1u);
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return elem_at(size_ - 1u);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(map_, start_off_);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(map_, start_off_);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(map_, start_off_);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(map_, start_off_ + size_);
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(map_, start_off_ + size_);
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return const_iterator(map_, start_off_ + size_);
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return alloc_traits::max_size(alloc_);
        }

        constexpr void shrink_to_fit()
        {
            if (size_ == 0u)
            {
                release_all();
                return;
            }
            size_type first_blk = start_off_ / k_block_sz;
            size_type last_blk = (start_off_ + size_ - 1u) / k_block_sz;
            for (size_type i = 0u; i < first_blk; ++i)
            {
                if (map_[i] != nullptr)
                {
                    alloc_traits::deallocate(alloc_, map_[i], k_block_sz);
                    map_[i] = nullptr;
                }
            }
            for (size_type i = last_blk + 1u; i < map_cap_; ++i)
            {
                if (map_[i] != nullptr)
                {
                    alloc_traits::deallocate(alloc_, map_[i], k_block_sz);
                    map_[i] = nullptr;
                }
            }
        }

        constexpr void clear() noexcept
        {
            for (size_type i = 0u; i < size_; ++i)
            {
                alloc_traits::destroy(alloc_, to_address(addressof(elem_at(i))));
            }
            size_ = 0u;
            if (map_ != nullptr)
            {
                start_off_ = (map_cap_ / 2u) * k_block_sz;
            }
        }

        template <class... args>
        constexpr reference emplace_back(args&&... a)
        {
            ensure_back_slot();
            size_type phys = start_off_ + size_;
            pointer dst = map_[phys / k_block_sz] + (phys % k_block_sz);
            alloc_traits::construct(alloc_, to_address(dst), std::forward<args>(a)...);
            ++size_;
            return *dst;
        }

        constexpr void push_back(const t& value)
        {
            emplace_back(value);
        }

        constexpr void push_back(t&& value)
        {
            emplace_back(std::move(value));
        }

        template <class... args>
        constexpr reference emplace_front(args&&... a)
        {
            ensure_front_slot();
            size_type phys = start_off_ - 1u;
            pointer dst = map_[phys / k_block_sz] + (phys % k_block_sz);
            alloc_traits::construct(alloc_, to_address(dst), std::forward<args>(a)...);
            --start_off_;
            ++size_;
            return *dst;
        }

        constexpr void push_front(const t& value)
        {
            emplace_front(value);
        }

        constexpr void push_front(t&& value)
        {
            emplace_front(std::move(value));
        }

        constexpr void pop_back() noexcept
        {
            if (size_ > 0u)
            {
                --size_;
                alloc_traits::destroy(alloc_, to_address(addressof(elem_at(size_))));
            }
        }

        constexpr void pop_front() noexcept
        {
            if (size_ > 0u)
            {
                alloc_traits::destroy(alloc_, to_address(addressof(elem_at(0u))));
                ++start_off_;
                --size_;
            }
        }

        template <class... args>
        constexpr iterator emplace(const_iterator pos, args&&... a)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            if (idx == 0u)
            {
                emplace_front(std::forward<args>(a)...);
                return begin();
            }
            if (idx == size_)
            {
                emplace_back(std::forward<args>(a)...);
                return begin() + static_cast<difference_type>(idx);
            }
            t staged(std::forward<args>(a)...);
            if (idx < size_ / 2u)
            {
                push_front(std::move(front()));
                for (size_type i = 1u; i < idx; ++i)
                {
                    elem_at(i) = std::move(elem_at(i + 1u));
                }
                elem_at(idx) = std::move(staged);
            }
            else
            {
                push_back(std::move(back()));
                for (size_type i = size_ - 2u; i > idx; --i)
                {
                    elem_at(i) = std::move(elem_at(i - 1u));
                }
                elem_at(idx) = std::move(staged);
            }
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr iterator insert(const_iterator pos, const t& value)
        {
            return emplace(pos, value);
        }

        constexpr iterator insert(const_iterator pos, t&& value)
        {
            return emplace(pos, std::move(value));
        }

        constexpr iterator insert(const_iterator pos, size_type count, const t& value)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            t staged(value);
            for (size_type i = 0u; i < count; ++i)
            {
                emplace(begin() + static_cast<difference_type>(idx + i), staged);
            }
            return begin() + static_cast<difference_type>(idx);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert(const_iterator pos, input_it first, input_it last)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            deque tmp(first, last, alloc_);
            size_type off = 0u;
            for (auto& v : tmp)
            {
                emplace(begin() + static_cast<difference_type>(idx + off), std::move(v));
                ++off;
            }
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr iterator insert(const_iterator pos, initializer_list<t> il)
        {
            return insert(pos, il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr iterator insert_range(const_iterator pos, r&& rg)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            deque tmp(from_range, std::forward<r>(rg), alloc_);
            size_type off = 0u;
            for (auto& v : tmp)
            {
                emplace(begin() + static_cast<difference_type>(idx + off), std::move(v));
                ++off;
            }
            return begin() + static_cast<difference_type>(idx);
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void append_range(r&& rg)
        {
            for (auto&& val : rg)
            {
                emplace_back(std::forward<decltype(val)>(val));
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void prepend_range(r&& rg)
        {
            deque tmp(from_range, std::forward<r>(rg), alloc_);
            for (size_type i = tmp.size(); i > 0u; --i)
            {
                push_front(std::move(tmp[i - 1u]));
            }
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = static_cast<size_type>(pos - cbegin());
            if (idx < size_ / 2u)
            {
                for (size_type i = idx; i > 0u; --i)
                {
                    elem_at(i) = std::move(elem_at(i - 1u));
                }
                pop_front();
            }
            else
            {
                for (size_type i = idx + 1u; i < size_; ++i)
                {
                    elem_at(i - 1u) = std::move(elem_at(i));
                }
                pop_back();
            }
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            size_type idx = static_cast<size_type>(first - cbegin());
            size_type cnt = static_cast<size_type>(last - first);
            if (cnt != 0u)
            {
                for (size_type i = idx + cnt; i < size_; ++i)
                {
                    elem_at(i - cnt) = std::move(elem_at(i));
                }
                for (size_type i = 0u; i < cnt; ++i)
                {
                    pop_back();
                }
            }
            return begin() + static_cast<difference_type>(idx);
        }

        constexpr void resize(size_type count)
        {
            while (size_ > count)
            {
                pop_back();
            }
            while (size_ < count)
            {
                emplace_back();
            }
        }

        constexpr void resize(size_type count, const value_type& value)
        {
            if (count > size_)
            {
                t staged(value);
                while (size_ < count)
                {
                    push_back(staged);
                }
            }
            else
            {
                while (size_ > count)
                {
                    pop_back();
                }
            }
        }

        constexpr void swap(deque& other) noexcept(
            alloc_traits::propagate_on_container_swap::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (alloc_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            swap_storage(other);
        }

    private:
        constexpr void swap_storage(deque& other) noexcept
        {
            std::swap(map_, other.map_);
            std::swap(map_cap_, other.map_cap_);
            std::swap(start_off_, other.start_off_);
            std::swap(size_, other.size_);
        }
    };

    template <class t, class alloc>
    [[nodiscard]] constexpr bool operator==(const deque<t, alloc>& lhs, const deque<t, alloc>& rhs)
    {
        return lhs.size() == rhs.size()
               && luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const deque<t, alloc>& lhs,
        const deque<t, alloc>& rhs
    )
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    constexpr void swap(deque<t, alloc>& lhs, deque<t, alloc>& rhs) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class t, class alloc, class u>
    constexpr typename deque<t, alloc>::size_type erase(deque<t, alloc>& c, const u& value)
    {
        auto it = remove(c.begin(), c.end(), value);
        auto r = static_cast<typename deque<t, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    template <class t, class alloc, class pred>
    constexpr typename deque<t, alloc>::size_type erase_if(deque<t, alloc>& c, pred p)
    {
        auto it = remove_if(c.begin(), c.end(), p);
        auto r = static_cast<typename deque<t, alloc>::size_type>(c.end() - it);
        c.erase(it, c.end());
        return r;
    }

    // -------------------------------------------------------------------------
    // std::list<t, alloc>
    // -------------------------------------------------------------------------

    template <class t, class alloc = allocator<t>>
    class list
    {
        static_assert(
            is_same_v<t, typename allocator_traits<alloc>::value_type>,
            "std::list allocator::value_type must match T"
        );

        struct node_base
        {
            node_base* prev = nullptr;
            node_base* next = nullptr;
        };

        struct node : node_base
        {
            union storage_u
            {
                unsigned char uninit;
                t val;

                constexpr storage_u() noexcept
                    : uninit(0u)
                {
                }

                constexpr ~storage_u()
                {
                }
            };

            storage_u data;

            constexpr node() noexcept = default;
        };

        using node_alloc = typename allocator_traits<alloc>::template rebind_alloc<node>;
        using node_traits = allocator_traits<node_alloc>;

    public:
        using value_type = t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

        class const_iterator;

        class iterator
        {
            friend class list;
            friend class const_iterator;

            node_base* cur_ = nullptr;

            constexpr explicit iterator(node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = bidirectional_iterator_tag;
            using value_type = t;
            using difference_type = list::difference_type;
            using pointer = list::pointer;
            using reference = t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<node*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(static_cast<node*>(cur_)->data.val);
            }

            constexpr iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                cur_ = cur_->next;
                return tmp;
            }

            constexpr iterator& operator--() noexcept
            {
                cur_ = cur_->prev;
                return *this;
            }

            constexpr iterator operator--(int) noexcept
            {
                iterator tmp(*this);
                cur_ = cur_->prev;
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        class const_iterator
        {
            friend class list;

            const node_base* cur_ = nullptr;

            constexpr explicit const_iterator(const node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = bidirectional_iterator_tag;
            using value_type = t;
            using difference_type = list::difference_type;
            using pointer = list::const_pointer;
            using reference = const t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : cur_(it.cur_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<const node*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(static_cast<const node*>(cur_)->data.val);
            }

            constexpr const_iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                cur_ = cur_->next;
                return tmp;
            }

            constexpr const_iterator& operator--() noexcept
            {
                cur_ = cur_->prev;
                return *this;
            }

            constexpr const_iterator operator--(int) noexcept
            {
                const_iterator tmp(*this);
                cur_ = cur_->prev;
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        node_base head_;
        size_type size_ = 0u;
        [[no_unique_address]] node_alloc alloc_;

        constexpr void init_sentinel() noexcept
        {
            head_.next = addressof(head_);
            head_.prev = addressof(head_);
            size_ = 0u;
        }

        template <class... args>
        constexpr node* create_node(args&&... a)
        {
            node* n = node_traits::allocate(alloc_, 1u);
            luna::seq_detail::node_guard<node_alloc> guard(alloc_, n);
            construct_at(n);
            node_traits::construct(alloc_, addressof(n->data.val), std::forward<args>(a)...);
            guard.release();
            return n;
        }

        constexpr void destroy_node(node* n) noexcept
        {
            node_traits::destroy(alloc_, addressof(n->data.val));
            destroy_at(n);
            node_traits::deallocate(alloc_, n, 1u);
        }

        constexpr void link_before(node_base* pos, node_base* n) noexcept
        {
            n->next = pos;
            n->prev = pos->prev;
            pos->prev->next = n;
            pos->prev = n;
            ++size_;
        }

        constexpr void unlink_range(node_base* first, node_base* last) noexcept
        {
            first->prev->next = last;
            last->prev = first->prev;
        }

        constexpr void transfer_before(node_base* pos, node_base* first, node_base* last) noexcept
        {
            if (first == last)
            {
                return;
            }
            node_base* tail = last->prev;
            unlink_range(first, last);
            first->prev = pos->prev;
            tail->next = pos;
            pos->prev->next = first;
            pos->prev = tail;
        }

        constexpr void steal_from(list& other) noexcept
        {
            if (other.size_ == 0u)
            {
                init_sentinel();
                return;
            }
            head_.next = other.head_.next;
            head_.prev = other.head_.prev;
            head_.next->prev = addressof(head_);
            head_.prev->next = addressof(head_);
            size_ = other.size_;
            other.init_sentinel();
        }

    public:
        constexpr list() noexcept(noexcept(alloc()))
            : alloc_()
        {
            init_sentinel();
        }

        constexpr explicit list(const alloc& a) noexcept
            : alloc_(a)
        {
            init_sentinel();
        }

        constexpr explicit list(size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            init_sentinel();
            for (size_type i = 0u; i < count; ++i)
            {
                emplace_back();
            }
        }

        constexpr list(size_type count, const t& value, const alloc& a = alloc())
            : alloc_(a)
        {
            init_sentinel();
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr list(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            init_sentinel();
            assign(first, last);
        }

        constexpr list(initializer_list<t> il, const alloc& a = alloc())
            : alloc_(a)
        {
            init_sentinel();
            assign(il.begin(), il.end());
        }

        constexpr list(const list& other)
            : alloc_(node_traits::select_on_container_copy_construction(other.alloc_))
        {
            init_sentinel();
            assign(other.begin(), other.end());
        }

        constexpr list(const list& other, const alloc& a)
            : alloc_(a)
        {
            init_sentinel();
            assign(other.begin(), other.end());
        }

        constexpr list(list&& other) noexcept
            : alloc_(std::move(other.alloc_))
        {
            steal_from(other);
        }

        constexpr list(list&& other, const alloc& a)
            : alloc_(a)
        {
            init_sentinel();
            if (alloc_ == other.alloc_)
            {
                steal_from(other);
            }
            else
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr list(from_range_t, r&& rg, const alloc& a = alloc())
            : alloc_(a)
        {
            init_sentinel();
            assign_range(std::forward<r>(rg));
        }

        constexpr ~list()
        {
            clear();
        }

        constexpr list& operator=(const list& other)
        {
            if (this != &other)
            {
                if constexpr (node_traits::propagate_on_container_copy_assignment::value)
                {
                    if (alloc_ != other.alloc_)
                    {
                        clear();
                        alloc_ = other.alloc_;
                    }
                }
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr list& operator=(list&& other) noexcept(
            node_traits::propagate_on_container_move_assignment::value
            || node_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                if constexpr (node_traits::propagate_on_container_move_assignment::value)
                {
                    clear();
                    alloc_ = std::move(other.alloc_);
                    steal_from(other);
                }
                else if (alloc_ == other.alloc_)
                {
                    clear();
                    steal_from(other);
                }
                else
                {
                    assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
                }
            }
            return *this;
        }

        constexpr list& operator=(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            list fresh(alloc_);
            for (size_type i = 0u; i < count; ++i)
            {
                fresh.push_back(value);
            }
            clear();
            steal_from(fresh);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            list fresh(alloc_);
            for (; first != last; ++first)
            {
                fresh.emplace_back(*first);
            }
            clear();
            steal_from(fresh);
        }

        constexpr void assign(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void assign_range(r&& rg)
        {
            list fresh(alloc_);
            for (auto&& val : rg)
            {
                fresh.emplace_back(std::forward<decltype(val)>(val));
            }
            clear();
            steal_from(fresh);
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(alloc_);
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return *begin();
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return *begin();
        }

        [[nodiscard]] constexpr reference back() noexcept
        {
            return static_cast<node*>(head_.prev)->data.val;
        }

        [[nodiscard]] constexpr const_reference back() const noexcept
        {
            return static_cast<const node*>(head_.prev)->data.val;
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(head_.next);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(head_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(head_.next);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(addressof(head_));
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(addressof(head_));
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return const_iterator(addressof(head_));
        }

        [[nodiscard]] constexpr reverse_iterator rbegin() noexcept
        {
            return reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr reverse_iterator rend() noexcept
        {
            return reverse_iterator(begin());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return node_traits::max_size(alloc_);
        }

        constexpr void clear() noexcept
        {
            node_base* cur = head_.next;
            while (cur != addressof(head_))
            {
                node_base* nxt = cur->next;
                destroy_node(static_cast<node*>(cur));
                cur = nxt;
            }
            init_sentinel();
        }

        template <class... args>
        constexpr iterator emplace(const_iterator pos, args&&... a)
        {
            node* n = create_node(std::forward<args>(a)...);
            link_before(const_cast<node_base*>(pos.cur_), n);
            return iterator(n);
        }

        constexpr iterator insert(const_iterator pos, const t& value)
        {
            return emplace(pos, value);
        }

        constexpr iterator insert(const_iterator pos, t&& value)
        {
            return emplace(pos, std::move(value));
        }

        constexpr iterator insert(const_iterator pos, size_type count, const t& value)
        {
            list tmp(count, value, alloc_);
            if (tmp.empty())
            {
                return iterator(const_cast<node_base*>(pos.cur_));
            }
            iterator first_inserted(tmp.head_.next);
            splice(pos, tmp);
            return first_inserted;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert(const_iterator pos, input_it first, input_it last)
        {
            list tmp(first, last, alloc_);
            if (tmp.empty())
            {
                return iterator(const_cast<node_base*>(pos.cur_));
            }
            iterator first_inserted(tmp.head_.next);
            splice(pos, tmp);
            return first_inserted;
        }

        constexpr iterator insert(const_iterator pos, initializer_list<t> il)
        {
            return insert(pos, il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr iterator insert_range(const_iterator pos, r&& rg)
        {
            list tmp(from_range, std::forward<r>(rg), alloc_);
            if (tmp.empty())
            {
                return iterator(const_cast<node_base*>(pos.cur_));
            }
            iterator first_inserted(tmp.head_.next);
            splice(pos, tmp);
            return first_inserted;
        }

        constexpr iterator erase(const_iterator pos)
        {
            node_base* p = const_cast<node_base*>(pos.cur_);
            node_base* nxt = p->next;
            unlink_range(p, nxt);
            --size_;
            destroy_node(static_cast<node*>(p));
            return iterator(nxt);
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return iterator(const_cast<node_base*>(last.cur_));
        }

        template <class... args>
        constexpr reference emplace_back(args&&... a)
        {
            return *emplace(cend(), std::forward<args>(a)...);
        }

        constexpr void push_back(const t& value)
        {
            emplace_back(value);
        }

        constexpr void push_back(t&& value)
        {
            emplace_back(std::move(value));
        }

        template <class... args>
        constexpr reference emplace_front(args&&... a)
        {
            return *emplace(cbegin(), std::forward<args>(a)...);
        }

        constexpr void push_front(const t& value)
        {
            emplace_front(value);
        }

        constexpr void push_front(t&& value)
        {
            emplace_front(std::move(value));
        }

        constexpr void pop_back() noexcept
        {
            if (size_ > 0u)
            {
                erase(const_iterator(head_.prev));
            }
        }

        constexpr void pop_front() noexcept
        {
            if (size_ > 0u)
            {
                erase(cbegin());
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void append_range(r&& rg)
        {
            insert_range(cend(), std::forward<r>(rg));
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void prepend_range(r&& rg)
        {
            insert_range(cbegin(), std::forward<r>(rg));
        }

        constexpr void resize(size_type count)
        {
            while (size_ > count)
            {
                pop_back();
            }
            while (size_ < count)
            {
                emplace_back();
            }
        }

        constexpr void resize(size_type count, const value_type& value)
        {
            while (size_ > count)
            {
                pop_back();
            }
            while (size_ < count)
            {
                push_back(value);
            }
        }

        constexpr void swap(list& other) noexcept(
            node_traits::propagate_on_container_swap::value
            || node_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            list tmp_a;
            tmp_a.steal_from(*this);
            steal_from(other);
            other.steal_from(tmp_a);
        }

        constexpr void splice(const_iterator pos, list& other)
        {
            if (this != &other && !other.empty())
            {
                size_type n = other.size_;
                transfer_before(
                    const_cast<node_base*>(pos.cur_),
                    other.head_.next,
                    addressof(other.head_)
                );
                size_ += n;
                other.init_sentinel();
            }
        }

        constexpr void splice(const_iterator pos, list&& other)
        {
            splice(pos, other);
        }

        constexpr void splice(const_iterator pos, list& other, const_iterator it)
        {
            node_base* p = const_cast<node_base*>(it.cur_);
            node_base* target = const_cast<node_base*>(pos.cur_);
            if (target == p || target == p->next)
            {
                return;
            }
            transfer_before(target, p, p->next);
            if (this != &other)
            {
                ++size_;
                --other.size_;
            }
        }

        constexpr void splice(const_iterator pos, list&& other, const_iterator it)
        {
            splice(pos, other, it);
        }

        constexpr void splice(
            const_iterator pos,
            list& other,
            const_iterator first,
            const_iterator last
        )
        {
            if (first == last)
            {
                return;
            }
            size_type n = 0u;
            if (this != &other)
            {
                for (auto it = first; it != last; ++it)
                {
                    ++n;
                }
            }
            transfer_before(
                const_cast<node_base*>(pos.cur_),
                const_cast<node_base*>(first.cur_),
                const_cast<node_base*>(last.cur_)
            );
            if (this != &other)
            {
                size_ += n;
                other.size_ -= n;
            }
        }

        constexpr void splice(
            const_iterator pos,
            list&& other,
            const_iterator first,
            const_iterator last
        )
        {
            splice(pos, other, first, last);
        }

        constexpr size_type remove(const t& value)
        {
            size_type removed = 0u;
            for (auto it = cbegin(); it != cend();)
            {
                if (*it == value)
                {
                    it = erase(it);
                    ++removed;
                }
                else
                {
                    ++it;
                }
            }
            return removed;
        }

        template <class pred>
        constexpr size_type remove_if(pred p)
        {
            size_type removed = 0u;
            for (auto it = cbegin(); it != cend();)
            {
                if (p(*it))
                {
                    it = erase(it);
                    ++removed;
                }
                else
                {
                    ++it;
                }
            }
            return removed;
        }

        template <class binary_pred>
        constexpr size_type unique(binary_pred p)
        {
            if (size_ < 2u)
            {
                return 0u;
            }
            size_type removed = 0u;
            auto prev = cbegin();
            auto it = prev;
            ++it;
            while (it != cend())
            {
                if (p(*prev, *it))
                {
                    it = erase(it);
                    ++removed;
                }
                else
                {
                    prev = it;
                    ++it;
                }
            }
            return removed;
        }

        constexpr size_type unique()
        {
            return unique(equal_to<t>());
        }

        template <class comp>
        constexpr void merge(list& other, comp cmp)
        {
            if (this == &other)
            {
                return;
            }
            auto it1 = cbegin();
            auto it2 = other.cbegin();
            while (it1 != cend() && it2 != other.cend())
            {
                if (cmp(*it2, *it1))
                {
                    auto nxt = it2;
                    ++nxt;
                    splice(it1, other, it2);
                    it2 = nxt;
                }
                else
                {
                    ++it1;
                }
            }
            if (!other.empty())
            {
                splice(cend(), other);
            }
        }

        template <class comp>
        constexpr void merge(list&& other, comp cmp)
        {
            merge(other, cmp);
        }

        constexpr void merge(list& other)
        {
            merge(other, less<t>());
        }

        constexpr void merge(list&& other)
        {
            merge(other, less<t>());
        }

        template <class comp>
        constexpr void sort(comp cmp)
        {
            if (size_ < 2u)
            {
                return;
            }
            list carry;
            list counter[64u];
            size_type fill = 0u;
            while (!empty())
            {
                carry.splice(carry.cbegin(), *this, cbegin());
                size_type i = 0u;
                while (i < fill && !counter[i].empty())
                {
                    counter[i].merge(carry, cmp);
                    carry.swap(counter[i]);
                    ++i;
                }
                carry.swap(counter[i]);
                if (i == fill)
                {
                    ++fill;
                }
            }
            for (size_type i = 1u; i < fill; ++i)
            {
                counter[i].merge(counter[i - 1u], cmp);
            }
            swap(counter[fill - 1u]);
        }

        constexpr void sort()
        {
            sort(less<t>());
        }

        constexpr void reverse() noexcept
        {
            if (size_ < 2u)
            {
                return;
            }
            node_base* cur = addressof(head_);
            do
            {
                node_base* tmp = cur->next;
                cur->next = cur->prev;
                cur->prev = tmp;
                cur = tmp;
            }
            while (cur != addressof(head_));
        }
    };

    template <class t, class alloc>
    [[nodiscard]] constexpr bool operator==(const list<t, alloc>& lhs, const list<t, alloc>& rhs)
    {
        return lhs.size() == rhs.size()
               && luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    [[nodiscard]] constexpr auto operator<=>(const list<t, alloc>& lhs, const list<t, alloc>& rhs)
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    constexpr void swap(list<t, alloc>& lhs, list<t, alloc>& rhs) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class t, class alloc, class u>
    constexpr typename list<t, alloc>::size_type erase(list<t, alloc>& c, const u& value)
    {
        return c.remove_if(
            [&](const auto& elem)
            {
                return elem == value;
            }
        );
    }

    template <class t, class alloc, class pred>
    constexpr typename list<t, alloc>::size_type erase_if(list<t, alloc>& c, pred p)
    {
        return c.remove_if(p);
    }

    // -------------------------------------------------------------------------
    // std::forward_list<t, alloc>
    // -------------------------------------------------------------------------

    template <class t, class alloc = allocator<t>>
    class forward_list
    {
        static_assert(
            is_same_v<t, typename allocator_traits<alloc>::value_type>,
            "std::forward_list allocator::value_type must match T"
        );

        struct node_base
        {
            node_base* next = nullptr;
        };

        struct node : node_base
        {
            union storage_u
            {
                unsigned char uninit;
                t val;

                constexpr storage_u() noexcept
                    : uninit(0u)
                {
                }

                constexpr ~storage_u()
                {
                }
            };

            storage_u data;

            constexpr node() noexcept = default;
        };

        using node_alloc = typename allocator_traits<alloc>::template rebind_alloc<node>;
        using node_traits = allocator_traits<node_alloc>;

    public:
        using value_type = t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

        class const_iterator;

        class iterator
        {
            friend class forward_list;
            friend class const_iterator;

            node_base* cur_ = nullptr;

            constexpr explicit iterator(node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = forward_iterator_tag;
            using value_type = t;
            using difference_type = forward_list::difference_type;
            using pointer = forward_list::pointer;
            using reference = t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<node*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(static_cast<node*>(cur_)->data.val);
            }

            constexpr iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                cur_ = cur_->next;
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        class const_iterator
        {
            friend class forward_list;

            const node_base* cur_ = nullptr;

            constexpr explicit const_iterator(const node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = forward_iterator_tag;
            using value_type = t;
            using difference_type = forward_list::difference_type;
            using pointer = forward_list::const_pointer;
            using reference = const t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : cur_(it.cur_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<const node*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(static_cast<const node*>(cur_)->data.val);
            }

            constexpr const_iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                cur_ = cur_->next;
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

    private:
        node_base head_;
        [[no_unique_address]] node_alloc alloc_;

        template <class... args>
        constexpr node* create_node(args&&... a)
        {
            node* n = node_traits::allocate(alloc_, 1u);
            luna::seq_detail::node_guard<node_alloc> guard(alloc_, n);
            construct_at(n);
            node_traits::construct(alloc_, addressof(n->data.val), std::forward<args>(a)...);
            guard.release();
            return n;
        }

        constexpr void destroy_node(node* n) noexcept
        {
            node_traits::destroy(alloc_, addressof(n->data.val));
            destroy_at(n);
            node_traits::deallocate(alloc_, n, 1u);
        }

    public:
        constexpr forward_list() noexcept(noexcept(alloc()))
            : alloc_()
        {
        }

        constexpr explicit forward_list(const alloc& a) noexcept
            : alloc_(a)
        {
        }

        constexpr explicit forward_list(size_type count, const alloc& a = alloc())
            : alloc_(a)
        {
            node_base* tail = addressof(head_);
            for (size_type i = 0u; i < count; ++i)
            {
                node* n = create_node();
                tail->next = n;
                tail = n;
            }
        }

        constexpr forward_list(size_type count, const t& value, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr forward_list(input_it first, input_it last, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(first, last);
        }

        constexpr forward_list(initializer_list<t> il, const alloc& a = alloc())
            : alloc_(a)
        {
            assign(il.begin(), il.end());
        }

        constexpr forward_list(const forward_list& other)
            : alloc_(node_traits::select_on_container_copy_construction(other.alloc_))
        {
            assign(other.begin(), other.end());
        }

        constexpr forward_list(const forward_list& other, const alloc& a)
            : alloc_(a)
        {
            assign(other.begin(), other.end());
        }

        constexpr forward_list(forward_list&& other) noexcept
            : alloc_(std::move(other.alloc_))
        {
            head_.next = other.head_.next;
            other.head_.next = nullptr;
        }

        constexpr forward_list(forward_list&& other, const alloc& a)
            : alloc_(a)
        {
            if (alloc_ == other.alloc_)
            {
                head_.next = other.head_.next;
                other.head_.next = nullptr;
            }
            else
            {
                assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr forward_list(from_range_t, r&& rg, const alloc& a = alloc())
            : alloc_(a)
        {
            assign_range(std::forward<r>(rg));
        }

        constexpr ~forward_list()
        {
            clear();
        }

        constexpr forward_list& operator=(const forward_list& other)
        {
            if (this != &other)
            {
                if constexpr (node_traits::propagate_on_container_copy_assignment::value)
                {
                    if (alloc_ != other.alloc_)
                    {
                        clear();
                        alloc_ = other.alloc_;
                    }
                }
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr forward_list& operator=(forward_list&& other) noexcept(
            node_traits::propagate_on_container_move_assignment::value
            || node_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                if constexpr (node_traits::propagate_on_container_move_assignment::value)
                {
                    clear();
                    alloc_ = std::move(other.alloc_);
                    head_.next = other.head_.next;
                    other.head_.next = nullptr;
                }
                else if (alloc_ == other.alloc_)
                {
                    clear();
                    head_.next = other.head_.next;
                    other.head_.next = nullptr;
                }
                else
                {
                    assign(make_move_iterator(other.begin()), make_move_iterator(other.end()));
                }
            }
            return *this;
        }

        constexpr forward_list& operator=(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            forward_list fresh(alloc_);
            node_base* tail = addressof(fresh.head_);
            for (size_type i = 0u; i < count; ++i)
            {
                node* n = fresh.create_node(value);
                tail->next = n;
                tail = n;
            }
            clear();
            head_.next = fresh.head_.next;
            fresh.head_.next = nullptr;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            forward_list fresh(alloc_);
            node_base* tail = addressof(fresh.head_);
            for (; first != last; ++first)
            {
                node* n = fresh.create_node(*first);
                tail->next = n;
                tail = n;
            }
            clear();
            head_.next = fresh.head_.next;
            fresh.head_.next = nullptr;
        }

        constexpr void assign(initializer_list<t> il)
        {
            assign(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void assign_range(r&& rg)
        {
            forward_list fresh(alloc_);
            node_base* tail = addressof(fresh.head_);
            for (auto&& val : rg)
            {
                node* n = fresh.create_node(std::forward<decltype(val)>(val));
                tail->next = n;
                tail = n;
            }
            clear();
            head_.next = fresh.head_.next;
            fresh.head_.next = nullptr;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(alloc_);
        }

        [[nodiscard]] constexpr reference front() noexcept
        {
            return static_cast<node*>(head_.next)->data.val;
        }

        [[nodiscard]] constexpr const_reference front() const noexcept
        {
            return static_cast<const node*>(head_.next)->data.val;
        }

        [[nodiscard]] constexpr iterator before_begin() noexcept
        {
            return iterator(addressof(head_));
        }

        [[nodiscard]] constexpr const_iterator before_begin() const noexcept
        {
            return const_iterator(addressof(head_));
        }

        [[nodiscard]] constexpr const_iterator cbefore_begin() const noexcept
        {
            return const_iterator(addressof(head_));
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(head_.next);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(head_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(head_.next);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(nullptr);
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(nullptr);
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return const_iterator(nullptr);
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return head_.next == nullptr;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return node_traits::max_size(alloc_);
        }

        constexpr void clear() noexcept
        {
            node_base* cur = head_.next;
            while (cur != nullptr)
            {
                node_base* nxt = cur->next;
                destroy_node(static_cast<node*>(cur));
                cur = nxt;
            }
            head_.next = nullptr;
        }

        template <class... args>
        constexpr iterator emplace_after(const_iterator pos, args&&... a)
        {
            node* n = create_node(std::forward<args>(a)...);
            node_base* p = const_cast<node_base*>(pos.cur_);
            n->next = p->next;
            p->next = n;
            return iterator(n);
        }

        constexpr iterator insert_after(const_iterator pos, const t& value)
        {
            return emplace_after(pos, value);
        }

        constexpr iterator insert_after(const_iterator pos, t&& value)
        {
            return emplace_after(pos, std::move(value));
        }

        constexpr iterator insert_after(const_iterator pos, size_type count, const t& value)
        {
            forward_list tmp(count, value, alloc_);
            iterator ret(const_cast<node_base*>(pos.cur_));
            if (!tmp.empty())
            {
                node_base* tail = addressof(tmp.head_);
                while (tail->next != nullptr)
                {
                    tail = tail->next;
                }
                ret = iterator(tail);
                splice_after(pos, tmp);
            }
            return ret;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr iterator insert_after(const_iterator pos, input_it first, input_it last)
        {
            forward_list tmp(first, last, alloc_);
            iterator ret(const_cast<node_base*>(pos.cur_));
            if (!tmp.empty())
            {
                node_base* tail = addressof(tmp.head_);
                while (tail->next != nullptr)
                {
                    tail = tail->next;
                }
                ret = iterator(tail);
                splice_after(pos, tmp);
            }
            return ret;
        }

        constexpr iterator insert_after(const_iterator pos, initializer_list<t> il)
        {
            return insert_after(pos, il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr iterator insert_range_after(const_iterator pos, r&& rg)
        {
            forward_list tmp(from_range, std::forward<r>(rg), alloc_);
            iterator ret(const_cast<node_base*>(pos.cur_));
            if (!tmp.empty())
            {
                node_base* tail = addressof(tmp.head_);
                while (tail->next != nullptr)
                {
                    tail = tail->next;
                }
                ret = iterator(tail);
                splice_after(pos, tmp);
            }
            return ret;
        }

        constexpr iterator erase_after(const_iterator pos)
        {
            node_base* p = const_cast<node_base*>(pos.cur_);
            node_base* target = p->next;
            p->next = target->next;
            destroy_node(static_cast<node*>(target));
            return iterator(p->next);
        }

        constexpr iterator erase_after(const_iterator first, const_iterator last)
        {
            node_base* p = const_cast<node_base*>(first.cur_);
            node_base* stop = const_cast<node_base*>(last.cur_);
            while (p->next != stop)
            {
                node_base* target = p->next;
                p->next = target->next;
                destroy_node(static_cast<node*>(target));
            }
            return iterator(stop);
        }

        template <class... args>
        constexpr reference emplace_front(args&&... a)
        {
            return *emplace_after(cbefore_begin(), std::forward<args>(a)...);
        }

        constexpr void push_front(const t& value)
        {
            emplace_front(value);
        }

        constexpr void push_front(t&& value)
        {
            emplace_front(std::move(value));
        }

        constexpr void pop_front() noexcept
        {
            if (!empty())
            {
                erase_after(cbefore_begin());
            }
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void prepend_range(r&& rg)
        {
            insert_range_after(cbefore_begin(), std::forward<r>(rg));
        }

        constexpr void resize(size_type count)
        {
            node_base* cur = addressof(head_);
            size_type idx = 0u;
            while (cur->next != nullptr && idx < count)
            {
                cur = cur->next;
                ++idx;
            }
            if (cur->next != nullptr)
            {
                erase_after(const_iterator(cur), cend());
            }
            else
            {
                while (idx < count)
                {
                    cur = emplace_after(const_iterator(cur)).cur_;
                    ++idx;
                }
            }
        }

        constexpr void resize(size_type count, const value_type& value)
        {
            node_base* cur = addressof(head_);
            size_type idx = 0u;
            while (cur->next != nullptr && idx < count)
            {
                cur = cur->next;
                ++idx;
            }
            if (cur->next != nullptr)
            {
                erase_after(const_iterator(cur), cend());
            }
            else
            {
                while (idx < count)
                {
                    cur = emplace_after(const_iterator(cur), value).cur_;
                    ++idx;
                }
            }
        }

        constexpr void swap(forward_list& other) noexcept(
            node_traits::propagate_on_container_swap::value
            || node_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(head_.next, other.head_.next);
        }

        constexpr void splice_after(const_iterator pos, forward_list& other)
        {
            if (this != &other && !other.empty())
            {
                splice_after(pos, other, other.cbefore_begin(), other.cend());
            }
        }

        constexpr void splice_after(const_iterator pos, forward_list&& other)
        {
            splice_after(pos, other);
        }

        constexpr void splice_after(const_iterator pos, forward_list& other, const_iterator it)
        {
            auto nxt = it;
            ++nxt;
            if (pos == it || pos == nxt)
            {
                return;
            }
            node_base* p = const_cast<node_base*>(pos.cur_);
            node_base* prev_it = const_cast<node_base*>(it.cur_);
            node_base* moved = prev_it->next;
            prev_it->next = moved->next;
            moved->next = p->next;
            p->next = moved;
            (void)other;
        }

        constexpr void splice_after(const_iterator pos, forward_list&& other, const_iterator it)
        {
            splice_after(pos, other, it);
        }

        constexpr void splice_after(
            const_iterator pos,
            forward_list& other,
            const_iterator first,
            const_iterator last
        )
        {
            if (first == last)
            {
                return;
            }
            node_base* p = const_cast<node_base*>(pos.cur_);
            node_base* f = const_cast<node_base*>(first.cur_);
            node_base* l = const_cast<node_base*>(last.cur_);
            if (f->next == l)
            {
                return;
            }
            node_base* tail = f->next;
            while (tail->next != l)
            {
                tail = tail->next;
            }
            node_base* moved_first = f->next;
            f->next = l;
            tail->next = p->next;
            p->next = moved_first;
            (void)other;
        }

        constexpr void splice_after(
            const_iterator pos,
            forward_list&& other,
            const_iterator first,
            const_iterator last
        )
        {
            splice_after(pos, other, first, last);
        }

        constexpr size_type remove(const t& value)
        {
            return remove_if(
                [&](const t& elem)
                {
                    return elem == value;
                }
            );
        }

        template <class pred>
        constexpr size_type remove_if(pred p)
        {
            size_type removed = 0u;
            node_base* prev = addressof(head_);
            while (prev->next != nullptr)
            {
                node* cur = static_cast<node*>(prev->next);
                if (p(cur->data.val))
                {
                    prev->next = cur->next;
                    destroy_node(cur);
                    ++removed;
                }
                else
                {
                    prev = cur;
                }
            }
            return removed;
        }

        template <class binary_pred>
        constexpr size_type unique(binary_pred p)
        {
            if (empty())
            {
                return 0u;
            }
            size_type removed = 0u;
            node* cur = static_cast<node*>(head_.next);
            while (cur->next != nullptr)
            {
                node* nxt = static_cast<node*>(cur->next);
                if (p(cur->data.val, nxt->data.val))
                {
                    cur->next = nxt->next;
                    destroy_node(nxt);
                    ++removed;
                }
                else
                {
                    cur = nxt;
                }
            }
            return removed;
        }

        constexpr size_type unique()
        {
            return unique(equal_to<t>());
        }

        template <class comp>
        constexpr void merge(forward_list& other, comp cmp)
        {
            if (this == &other)
            {
                return;
            }
            node_base* prev = addressof(head_);
            while (prev->next != nullptr && other.head_.next != nullptr)
            {
                node* n1 = static_cast<node*>(prev->next);
                node* n2 = static_cast<node*>(other.head_.next);
                if (cmp(n2->data.val, n1->data.val))
                {
                    other.head_.next = n2->next;
                    n2->next = n1;
                    prev->next = n2;
                    prev = n2;
                }
                else
                {
                    prev = n1;
                }
            }
            if (other.head_.next != nullptr)
            {
                prev->next = other.head_.next;
                other.head_.next = nullptr;
            }
        }

        template <class comp>
        constexpr void merge(forward_list&& other, comp cmp)
        {
            merge(other, cmp);
        }

        constexpr void merge(forward_list& other)
        {
            merge(other, less<t>());
        }

        constexpr void merge(forward_list&& other)
        {
            merge(other, less<t>());
        }

        template <class comp>
        constexpr void sort(comp cmp)
        {
            if (head_.next == nullptr || head_.next->next == nullptr)
            {
                return;
            }
            forward_list carry;
            forward_list counter[64u];
            size_type fill = 0u;
            while (!empty())
            {
                carry.splice_after(carry.cbefore_begin(), *this, cbefore_begin());
                size_type i = 0u;
                while (i < fill && !counter[i].empty())
                {
                    counter[i].merge(carry, cmp);
                    carry.swap(counter[i]);
                    ++i;
                }
                carry.swap(counter[i]);
                if (i == fill)
                {
                    ++fill;
                }
            }
            for (size_type i = 1u; i < fill; ++i)
            {
                counter[i].merge(counter[i - 1u], cmp);
            }
            swap(counter[fill - 1u]);
        }

        constexpr void sort()
        {
            sort(less<t>());
        }

        constexpr void reverse() noexcept
        {
            node_base* prev = nullptr;
            node_base* cur = head_.next;
            while (cur != nullptr)
            {
                node_base* nxt = cur->next;
                cur->next = prev;
                prev = cur;
                cur = nxt;
            }
            head_.next = prev;
        }
    };

    template <class t, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const forward_list<t, alloc>& lhs,
        const forward_list<t, alloc>& rhs
    )
    {
        return luna::seq_detail::seq_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const forward_list<t, alloc>& lhs,
        const forward_list<t, alloc>& rhs
    )
    {
        return luna::seq_detail::seq_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class t, class alloc>
    constexpr void swap(
        forward_list<t, alloc>& lhs,
        forward_list<t, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class t, class alloc, class u>
    constexpr typename forward_list<t, alloc>::size_type erase(
        forward_list<t, alloc>& c,
        const u& value
    )
    {
        return c.remove_if(
            [&](const auto& elem)
            {
                return elem == value;
            }
        );
    }

    template <class t, class alloc, class pred>
    constexpr typename forward_list<t, alloc>::size_type erase_if(
        forward_list<t, alloc>& c,
        pred p
    )
    {
        return c.remove_if(p);
    }

    // -------------------------------------------------------------------------
    // std::hive<t, alloc> (C++26 P0447R28)
    // -------------------------------------------------------------------------

    struct hive_limits
    {
        size_t min = 0u;
        size_t max = 0u;

        constexpr hive_limits(size_t mn, size_t mx) noexcept
            : min(mn)
            , max(mx)
        {
        }
    };

    template <class t, class alloc = allocator<t>>
    class hive
    {
        static_assert(
            is_same_v<t, typename allocator_traits<alloc>::value_type>,
            "std::hive allocator::value_type must match T"
        );

        struct slot_u
        {
            union val_u
            {
                unsigned char uninit;
                t val;

                constexpr val_u() noexcept
                    : uninit(0u)
                {
                }

                constexpr ~val_u()
                {
                }
            };

            val_u data;

            constexpr slot_u() noexcept = default;
        };

        struct group
        {
            group* prev = nullptr;
            group* next = nullptr;
            slot_u* slots = nullptr;
            bool* active = nullptr;
            size_t cap = 0u;
            size_t size = 0u;
            size_t first_free = 0u;
        };

        using slot_alloc = typename allocator_traits<alloc>::template rebind_alloc<slot_u>;
        using slot_traits = allocator_traits<slot_alloc>;
        using bool_alloc = typename allocator_traits<alloc>::template rebind_alloc<bool>;
        using bool_traits = allocator_traits<bool_alloc>;
        using grp_alloc = typename allocator_traits<alloc>::template rebind_alloc<group>;
        using grp_traits = allocator_traits<grp_alloc>;

    public:
        using value_type = t;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

        class const_iterator;

        class iterator
        {
            friend class hive;
            friend class const_iterator;

            group* grp_ = nullptr;
            size_t idx_ = 0u;

            constexpr iterator(group* g, size_t i) noexcept
                : grp_(g)
                , idx_(i)
            {
            }

            constexpr void advance_to_active() noexcept
            {
                while (grp_ != nullptr)
                {
                    while (idx_ < grp_->cap && !grp_->active[idx_])
                    {
                        ++idx_;
                    }
                    if (idx_ < grp_->cap)
                    {
                        return;
                    }
                    grp_ = grp_->next;
                    idx_ = 0u;
                }
            }

        public:
            using iterator_category = bidirectional_iterator_tag;
            using value_type = t;
            using difference_type = hive::difference_type;
            using pointer = t*;
            using reference = t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return grp_->slots[idx_].data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(grp_->slots[idx_].data.val);
            }

            constexpr iterator& operator++() noexcept
            {
                ++idx_;
                advance_to_active();
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                ++(*this);
                return tmp;
            }

            constexpr iterator& operator--() noexcept
            {
                while (grp_ != nullptr)
                {
                    if (idx_ > 0u)
                    {
                        --idx_;
                        if (grp_->active[idx_])
                        {
                            return *this;
                        }
                    }
                    else
                    {
                        grp_ = grp_->prev;
                        if (grp_ != nullptr)
                        {
                            idx_ = grp_->cap;
                        }
                    }
                }
                return *this;
            }

            constexpr iterator operator--(int) noexcept
            {
                iterator tmp(*this);
                --(*this);
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return grp_ == o.grp_ && idx_ == o.idx_;
            }
        };

        class const_iterator
        {
            friend class hive;

            const group* grp_ = nullptr;
            size_t idx_ = 0u;

            constexpr const_iterator(const group* g, size_t i) noexcept
                : grp_(g)
                , idx_(i)
            {
            }

            constexpr void advance_to_active() noexcept
            {
                while (grp_ != nullptr)
                {
                    while (idx_ < grp_->cap && !grp_->active[idx_])
                    {
                        ++idx_;
                    }
                    if (idx_ < grp_->cap)
                    {
                        return;
                    }
                    grp_ = grp_->next;
                    idx_ = 0u;
                }
            }

        public:
            using iterator_category = bidirectional_iterator_tag;
            using value_type = t;
            using difference_type = hive::difference_type;
            using pointer = const t*;
            using reference = const t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : grp_(it.grp_)
                , idx_(it.idx_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return grp_->slots[idx_].data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return addressof(grp_->slots[idx_].data.val);
            }

            constexpr const_iterator& operator++() noexcept
            {
                ++idx_;
                advance_to_active();
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                ++(*this);
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return grp_ == o.grp_ && idx_ == o.idx_;
            }
        };

        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        group* head_ = nullptr;
        group* tail_ = nullptr;
        size_type size_ = 0u;
        size_type cap_ = 0u;
        hive_limits limits_;
        [[no_unique_address]] alloc alloc_;

        constexpr group* allocate_group(size_t n)
        {
            grp_alloc ga(alloc_);
            slot_alloc sa(alloc_);
            bool_alloc ba(alloc_);
            group* g = grp_traits::allocate(ga, 1u);
            g->prev = nullptr;
            g->next = nullptr;
            g->slots = nullptr;
            g->active = nullptr;
            g->cap = n;
            g->size = 0u;
            g->first_free = 0u;
            try
            {
                g->slots = slot_traits::allocate(sa, n);
                g->active = bool_traits::allocate(ba, n);
            }
            catch (...)
            {
                if (g->slots != nullptr)
                {
                    slot_traits::deallocate(sa, g->slots, n);
                }
                grp_traits::deallocate(ga, g, 1u);
                throw;
            }
            for (size_t i = 0u; i < n; ++i)
            {
                construct_at(g->slots + i);
                g->active[i] = false;
            }
            return g;
        }

        constexpr void deallocate_group(group* g) noexcept
        {
            slot_alloc sa(alloc_);
            bool_alloc ba(alloc_);
            grp_alloc ga(alloc_);
            for (size_t i = 0u; i < g->cap; ++i)
            {
                if (g->active[i])
                {
                    alloc_traits::destroy(alloc_, addressof(g->slots[i].data.val));
                }
                destroy_at(g->slots + i);
            }
            bool_traits::deallocate(ba, g->active, g->cap);
            slot_traits::deallocate(sa, g->slots, g->cap);
            grp_traits::deallocate(ga, g, 1u);
        }

        constexpr size_t next_block_cap() const noexcept
        {
            if (tail_ == nullptr)
            {
                return limits_.min;
            }
            size_t doubled = tail_->cap * 2u;
            if (doubled > limits_.max)
            {
                doubled = limits_.max;
            }
            if (doubled < limits_.min)
            {
                doubled = limits_.min;
            }
            return doubled;
        }

        constexpr group* append_new_group(size_t n)
        {
            group* g = allocate_group(n);
            g->prev = tail_;
            if (tail_ != nullptr)
            {
                tail_->next = g;
            }
            else
            {
                head_ = g;
            }
            tail_ = g;
            cap_ += n;
            return g;
        }

        constexpr void unlink_and_free_group(group* g) noexcept
        {
            if (g->prev != nullptr)
            {
                g->prev->next = g->next;
            }
            else
            {
                head_ = g->next;
            }
            if (g->next != nullptr)
            {
                g->next->prev = g->prev;
            }
            else
            {
                tail_ = g->prev;
            }
            cap_ -= g->cap;
            deallocate_group(g);
        }

    public:
        constexpr hive() noexcept(noexcept(alloc()))
            : limits_(8u, 4096u)
            , alloc_()
        {
        }

        constexpr explicit hive(const alloc& a) noexcept
            : limits_(8u, 4096u)
            , alloc_(a)
        {
        }

        constexpr explicit hive(hive_limits lim, const alloc& a = alloc()) noexcept
            : limits_(lim)
            , alloc_(a)
        {
        }

        constexpr explicit hive(size_type count, const alloc& a = alloc())
            : limits_(8u, 4096u)
            , alloc_(a)
        {
            for (size_type i = 0u; i < count; ++i)
            {
                emplace();
            }
        }

        constexpr hive(size_type count, const t& value, const alloc& a = alloc())
            : limits_(8u, 4096u)
            , alloc_(a)
        {
            assign(count, value);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr hive(input_it first, input_it last, const alloc& a = alloc())
            : limits_(8u, 4096u)
            , alloc_(a)
        {
            assign(first, last);
        }

        constexpr hive(initializer_list<t> il, const alloc& a = alloc())
            : limits_(8u, 4096u)
            , alloc_(a)
        {
            assign(il.begin(), il.end());
        }

        constexpr hive(const hive& other)
            : limits_(other.limits_)
            , alloc_(alloc_traits::select_on_container_copy_construction(other.alloc_))
        {
            assign(other.begin(), other.end());
        }

        constexpr hive(hive&& other) noexcept
            : head_(other.head_)
            , tail_(other.tail_)
            , size_(other.size_)
            , cap_(other.cap_)
            , limits_(other.limits_)
            , alloc_(std::move(other.alloc_))
        {
            other.head_ = nullptr;
            other.tail_ = nullptr;
            other.size_ = 0u;
            other.cap_ = 0u;
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr hive(from_range_t, r&& rg, const alloc& a = alloc())
            : limits_(8u, 4096u)
            , alloc_(a)
        {
            insert_range(std::forward<r>(rg));
        }

        constexpr ~hive()
        {
            clear();
            while (head_ != nullptr)
            {
                group* nxt = head_->next;
                deallocate_group(head_);
                head_ = nxt;
            }
            tail_ = nullptr;
            cap_ = 0u;
        }

        constexpr hive& operator=(const hive& other)
        {
            if (this != &other)
            {
                if constexpr (alloc_traits::propagate_on_container_copy_assignment::value)
                {
                    if (alloc_ != other.alloc_)
                    {
                        clear();
                        trim_capacity();
                        alloc_ = other.alloc_;
                    }
                }
                assign(other.begin(), other.end());
            }
            return *this;
        }

        constexpr hive& operator=(hive&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this != &other)
            {
                clear();
                trim_capacity();
                if constexpr (alloc_traits::propagate_on_container_move_assignment::value)
                {
                    alloc_ = std::move(other.alloc_);
                }
                head_ = other.head_;
                tail_ = other.tail_;
                size_ = other.size_;
                cap_ = other.cap_;
                other.head_ = nullptr;
                other.tail_ = nullptr;
                other.size_ = 0u;
                other.cap_ = 0u;
            }
            return *this;
        }

        constexpr void assign(size_type count, const t& value)
        {
            clear();
            for (size_type i = 0u; i < count; ++i)
            {
                insert(value);
            }
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void assign(input_it first, input_it last)
        {
            clear();
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return alloc_;
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            iterator it(head_, 0u);
            it.advance_to_active();
            return it;
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            const_iterator it(head_, 0u);
            it.advance_to_active();
            return it;
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return begin();
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(nullptr, 0u);
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(nullptr, 0u);
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return const_iterator(nullptr, 0u);
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return size_;
        }

        [[nodiscard]] constexpr size_type capacity() const noexcept
        {
            return cap_;
        }

        [[nodiscard]] constexpr hive_limits block_capacity_limits() const noexcept
        {
            return limits_;
        }

        constexpr void reserve(size_type new_cap)
        {
            while (cap_ < new_cap)
            {
                size_t want = next_block_cap();
                append_new_group(want);
            }
        }

        constexpr void trim_capacity() noexcept
        {
            group* g = head_;
            while (g != nullptr)
            {
                group* nxt = g->next;
                if (g->size == 0u)
                {
                    unlink_and_free_group(g);
                }
                g = nxt;
            }
        }

        constexpr void shrink_to_fit() noexcept
        {
            trim_capacity();
        }

        constexpr void clear() noexcept
        {
            group* g = head_;
            while (g != nullptr)
            {
                for (size_t i = 0u; i < g->cap; ++i)
                {
                    if (g->active[i])
                    {
                        alloc_traits::destroy(alloc_, addressof(g->slots[i].data.val));
                        g->active[i] = false;
                    }
                }
                g->size = 0u;
                g->first_free = 0u;
                g = g->next;
            }
            size_ = 0u;
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            group* target = nullptr;
            size_t slot_idx = 0u;
            for (group* g = head_; g != nullptr; g = g->next)
            {
                if (g->size < g->cap)
                {
                    while (g->first_free < g->cap && g->active[g->first_free])
                    {
                        ++g->first_free;
                    }
                    if (g->first_free < g->cap)
                    {
                        target = g;
                        slot_idx = g->first_free;
                        break;
                    }
                }
            }
            if (target == nullptr)
            {
                target = append_new_group(next_block_cap());
                slot_idx = 0u;
            }
            alloc_traits::construct(
                alloc_,
                addressof(target->slots[slot_idx].data.val),
                std::forward<args>(a)...
            );
            target->active[slot_idx] = true;
            ++target->size;
            target->first_free = slot_idx + 1u;
            ++size_;
            return iterator(target, slot_idx);
        }

        constexpr iterator insert(const t& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(t&& value)
        {
            return emplace(std::move(value));
        }

        template <class r>
            requires ranges::input_range<r>
                     && is_convertible_v<ranges::range_reference_t<r>, t>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr iterator erase(const_iterator pos)
        {
            group* g = const_cast<group*>(pos.grp_);
            size_t idx = pos.idx_;
            iterator next_it(g, idx + 1u);
            next_it.advance_to_active();
            if (g != nullptr && idx < g->cap && g->active[idx])
            {
                alloc_traits::destroy(alloc_, addressof(g->slots[idx].data.val));
                g->active[idx] = false;
                --g->size;
                if (idx < g->first_free)
                {
                    g->first_free = idx;
                }
                --size_;
            }
            return next_it;
        }

        constexpr void splice(hive& other)
        {
            if (this == &other || other.empty())
            {
                return;
            }
            other.trim_capacity();
            if (other.head_ == nullptr)
            {
                return;
            }
            if (tail_ != nullptr)
            {
                tail_->next = other.head_;
                other.head_->prev = tail_;
                tail_ = other.tail_;
            }
            else
            {
                head_ = other.head_;
                tail_ = other.tail_;
            }
            size_ += other.size_;
            cap_ += other.cap_;
            other.head_ = nullptr;
            other.tail_ = nullptr;
            other.size_ = 0u;
            other.cap_ = 0u;
        }

        constexpr void splice(hive&& other)
        {
            splice(other);
        }

        template <class comp>
        constexpr void sort(comp cmp)
        {
            if (size_ < 2u)
            {
                return;
            }
            vector<t, alloc> tmp(alloc_);
            tmp.reserve(size_);
            for (auto it = begin(); it != end(); ++it)
            {
                tmp.push_back(std::move(*it));
            }
            std::sort(tmp.begin(), tmp.end(), cmp);
            auto vit = tmp.begin();
            for (auto it = begin(); it != end(); ++it, ++vit)
            {
                *it = std::move(*vit);
            }
        }

        constexpr void sort()
        {
            sort(less<t>());
        }

        template <class binary_pred>
        constexpr size_type unique(binary_pred p)
        {
            if (size_ < 2u)
            {
                return 0u;
            }
            size_type removed = 0u;
            auto prev = begin();
            auto it = prev;
            ++it;
            while (it != end())
            {
                if (p(*prev, *it))
                {
                    it = erase(it);
                    ++removed;
                }
                else
                {
                    prev = it;
                    ++it;
                }
            }
            return removed;
        }

        constexpr size_type unique()
        {
            return unique(equal_to<t>());
        }

        constexpr void swap(hive& other) noexcept(
            alloc_traits::propagate_on_container_swap::value
            || alloc_traits::is_always_equal::value
        )
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (alloc_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(head_, other.head_);
            std::swap(tail_, other.tail_);
            std::swap(size_, other.size_);
            std::swap(cap_, other.cap_);
            std::swap(limits_, other.limits_);
        }
    };

    template <class t, class alloc>
    constexpr void swap(hive<t, alloc>& lhs, hive<t, alloc>& rhs) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class t, class alloc, class u>
    constexpr typename hive<t, alloc>::size_type erase(hive<t, alloc>& c, const u& value)
    {
        typename hive<t, alloc>::size_type removed = 0u;
        for (auto it = c.begin(); it != c.end();)
        {
            if (*it == value)
            {
                it = c.erase(it);
                ++removed;
            }
            else
            {
                ++it;
            }
        }
        return removed;
    }

    template <class t, class alloc, class pred>
    constexpr typename hive<t, alloc>::size_type erase_if(hive<t, alloc>& c, pred p)
    {
        typename hive<t, alloc>::size_type removed = 0u;
        for (auto it = c.begin(); it != c.end();)
        {
            if (p(*it))
            {
                it = c.erase(it);
                ++removed;
            }
            else
            {
                ++it;
            }
        }
        return removed;
    }

    // -------------------------------------------------------------------------
    // Container Adaptors: stack, queue, priority_queue
    // -------------------------------------------------------------------------

    template <class t, class container = deque<t>>
    class stack
    {
    public:
        using container_type = container;
        using value_type = typename container::value_type;
        using size_type = typename container::size_type;
        using reference = typename container::reference;
        using const_reference = typename container::const_reference;

    protected:
        container c;

    public:
        constexpr stack()
            : c()
        {
        }

        constexpr explicit stack(const container& cont)
            : c(cont)
        {
        }

        constexpr explicit stack(container&& cont)
            : c(std::move(cont))
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr stack(input_it first, input_it last)
            : c(first, last)
        {
        }

        template <class alloc>
            requires uses_allocator_v<container, alloc>
        constexpr explicit stack(const alloc& a)
            : c(a)
        {
        }

        template <class alloc>
            requires uses_allocator_v<container, alloc>
        constexpr stack(const container& cont, const alloc& a)
            : c(cont, a)
        {
        }

        template <class alloc>
            requires uses_allocator_v<container, alloc>
        constexpr stack(container&& cont, const alloc& a)
            : c(std::move(cont), a)
        {
        }

        [[nodiscard]] constexpr reference top()
        {
            return c.back();
        }

        [[nodiscard]] constexpr const_reference top() const
        {
            return c.back();
        }

        [[nodiscard]] constexpr bool empty() const
        {
            return c.empty();
        }

        [[nodiscard]] constexpr size_type size() const
        {
            return c.size();
        }

        constexpr void push(const value_type& value)
        {
            c.push_back(value);
        }

        constexpr void push(value_type&& value)
        {
            c.push_back(std::move(value));
        }

        template <class... args>
        constexpr decltype(auto) emplace(args&&... a)
        {
            return c.emplace_back(std::forward<args>(a)...);
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void push_range(r&& rg)
        {
            c.append_range(std::forward<r>(rg));
        }

        constexpr void pop()
        {
            c.pop_back();
        }

        constexpr void swap(stack& other) noexcept(is_nothrow_swappable_v<container>)
        {
            std::swap(c, other.c);
        }

        [[nodiscard]] friend constexpr bool operator==(const stack& lhs, const stack& rhs)
        {
            return lhs.c == rhs.c;
        }

        [[nodiscard]] friend constexpr auto operator<=>(const stack& lhs, const stack& rhs)
        {
            return lhs.c <=> rhs.c;
        }
    };

    template <class t, class container>
    constexpr void swap(stack<t, container>& lhs, stack<t, container>& rhs) noexcept(
        noexcept(lhs.swap(rhs))
    )
    {
        lhs.swap(rhs);
    }

    template <class t, class container = deque<t>>
    class queue
    {
    public:
        using container_type = container;
        using value_type = typename container::value_type;
        using size_type = typename container::size_type;
        using reference = typename container::reference;
        using const_reference = typename container::const_reference;

    protected:
        container c;

    public:
        constexpr queue()
            : c()
        {
        }

        constexpr explicit queue(const container& cont)
            : c(cont)
        {
        }

        constexpr explicit queue(container&& cont)
            : c(std::move(cont))
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr queue(input_it first, input_it last)
            : c(first, last)
        {
        }

        template <class alloc>
            requires uses_allocator_v<container, alloc>
        constexpr explicit queue(const alloc& a)
            : c(a)
        {
        }

        [[nodiscard]] constexpr reference front()
        {
            return c.front();
        }

        [[nodiscard]] constexpr const_reference front() const
        {
            return c.front();
        }

        [[nodiscard]] constexpr reference back()
        {
            return c.back();
        }

        [[nodiscard]] constexpr const_reference back() const
        {
            return c.back();
        }

        [[nodiscard]] constexpr bool empty() const
        {
            return c.empty();
        }

        [[nodiscard]] constexpr size_type size() const
        {
            return c.size();
        }

        constexpr void push(const value_type& value)
        {
            c.push_back(value);
        }

        constexpr void push(value_type&& value)
        {
            c.push_back(std::move(value));
        }

        template <class... args>
        constexpr decltype(auto) emplace(args&&... a)
        {
            return c.emplace_back(std::forward<args>(a)...);
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void push_range(r&& rg)
        {
            c.append_range(std::forward<r>(rg));
        }

        constexpr void pop()
        {
            c.pop_front();
        }

        constexpr void swap(queue& other) noexcept(is_nothrow_swappable_v<container>)
        {
            std::swap(c, other.c);
        }

        [[nodiscard]] friend constexpr bool operator==(const queue& lhs, const queue& rhs)
        {
            return lhs.c == rhs.c;
        }

        [[nodiscard]] friend constexpr auto operator<=>(const queue& lhs, const queue& rhs)
        {
            return lhs.c <=> rhs.c;
        }
    };

    template <class t, class container>
    constexpr void swap(queue<t, container>& lhs, queue<t, container>& rhs) noexcept(
        noexcept(lhs.swap(rhs))
    )
    {
        lhs.swap(rhs);
    }

    template <
        class t,
        class container = vector<t>,
        class compare = less<typename container::value_type>>
    class priority_queue
    {
    public:
        using container_type = container;
        using value_compare = compare;
        using value_type = typename container::value_type;
        using size_type = typename container::size_type;
        using reference = typename container::reference;
        using const_reference = typename container::const_reference;

    protected:
        container c;
        [[no_unique_address]] compare comp;

    public:
        constexpr priority_queue()
            : c()
            , comp()
        {
        }

        constexpr explicit priority_queue(const compare& cmp)
            : c()
            , comp(cmp)
        {
        }

        constexpr priority_queue(const compare& cmp, const container& cont)
            : c(cont)
            , comp(cmp)
        {
            make_heap(c.begin(), c.end(), comp);
        }

        constexpr priority_queue(const compare& cmp, container&& cont)
            : c(std::move(cont))
            , comp(cmp)
        {
            make_heap(c.begin(), c.end(), comp);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr priority_queue(
            input_it first,
            input_it last,
            const compare& cmp = compare()
        )
            : c(first, last)
            , comp(cmp)
        {
            make_heap(c.begin(), c.end(), comp);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr priority_queue(
            input_it first,
            input_it last,
            const compare& cmp,
            const container& cont
        )
            : c(cont)
            , comp(cmp)
        {
            c.insert(c.end(), first, last);
            make_heap(c.begin(), c.end(), comp);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr priority_queue(
            input_it first,
            input_it last,
            const compare& cmp,
            container&& cont
        )
            : c(std::move(cont))
            , comp(cmp)
        {
            c.insert(c.end(), first, last);
            make_heap(c.begin(), c.end(), comp);
        }

        [[nodiscard]] constexpr bool empty() const
        {
            return c.empty();
        }

        [[nodiscard]] constexpr size_type size() const
        {
            return c.size();
        }

        [[nodiscard]] constexpr const_reference top() const
        {
            return c.front();
        }

        constexpr void push(const value_type& value)
        {
            c.push_back(value);
            push_heap(c.begin(), c.end(), comp);
        }

        constexpr void push(value_type&& value)
        {
            c.push_back(std::move(value));
            push_heap(c.begin(), c.end(), comp);
        }

        template <class... args>
        constexpr void emplace(args&&... a)
        {
            c.emplace_back(std::forward<args>(a)...);
            push_heap(c.begin(), c.end(), comp);
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void push_range(r&& rg)
        {
            c.append_range(std::forward<r>(rg));
            make_heap(c.begin(), c.end(), comp);
        }

        constexpr void pop()
        {
            pop_heap(c.begin(), c.end(), comp);
            c.pop_back();
        }

        constexpr void swap(priority_queue& other) noexcept(
            is_nothrow_swappable_v<container> && is_nothrow_swappable_v<compare>
        )
        {
            std::swap(c, other.c);
            std::swap(comp, other.comp);
        }
    };

    template <class t, class container, class compare>
    constexpr void swap(
        priority_queue<t, container, compare>& lhs,
        priority_queue<t, container, compare>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    namespace pmr
    {
        template <class t>
        using vector = std::vector<t, polymorphic_allocator<t>>;

        template <class t>
        using deque = std::deque<t, polymorphic_allocator<t>>;

        template <class t>
        using list = std::list<t, polymorphic_allocator<t>>;

        template <class t>
        using forward_list = std::forward_list<t, polymorphic_allocator<t>>;

        template <class t>
        using hive = std::hive<t, polymorphic_allocator<t>>;
    }

    static_assert(sizeof(inplace_vector<unsigned char, 0u>) == 1u);
    static_assert(sizeof(inplace_vector<unsigned char, 255u>) == 256u);
    static_assert(sizeof(inplace_vector<unsigned char, 256u>) == 258u);
    static_assert(sizeof(inplace_vector<unsigned char, 65535u>) == 65538u);
    static_assert(sizeof(inplace_vector<unsigned char, 65536u>) == 65540u);
}
