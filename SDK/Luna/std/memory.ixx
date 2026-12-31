/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.lifetime;
export import std.exception;
import pal.memory;
import pal.sync;

export namespace std
{
    template <class t, class... args>
        requires is_constructible_v<t, args...>
    constexpr auto construct_at(t* p, args&&... a) -> t*
    {
        return ::new (static_cast<void*>(p)) t(std::forward<args>(a)...);
    }

    template <class forward_it>
    constexpr auto destroy(forward_it first, forward_it last) noexcept -> void
    {
        for (; first != last; ++first)
        {
            std::destroy_at(std::addressof(*first));
        }
    }

    template <class forward_it, class size_t_arg>
    constexpr auto destroy_n(forward_it first, size_t_arg count) noexcept -> forward_it
    {
        for (; count > 0; ++first, --count)
        {
            std::destroy_at(std::addressof(*first));
        }
        return first;
    }

    template <class input_it, class fwd_it>
    constexpr auto uninitialized_copy(input_it first, input_it last, fwd_it d_first) -> fwd_it
    {
        fwd_it cur = d_first;
        if consteval
        {
            for (; first != last; ++first, ++cur)
            {
                std::construct_at(std::addressof(*cur), *first);
            }
            return cur;
        }
        else
        {
            try
            {
                for (; first != last; ++first, ++cur)
                {
                    std::construct_at(std::addressof(*cur), *first);
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(d_first, cur);
                throw;
            }
        }
    }

    template <class input_it, class size_t_arg, class fwd_it>
    constexpr auto uninitialized_copy_n(input_it first, size_t_arg count, fwd_it d_first) -> fwd_it
    {
        fwd_it cur = d_first;
        if consteval
        {
            for (; count > 0; ++first, ++cur, --count)
            {
                std::construct_at(std::addressof(*cur), *first);
            }
            return cur;
        }
        else
        {
            try
            {
                for (; count > 0; ++first, ++cur, --count)
                {
                    std::construct_at(std::addressof(*cur), *first);
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(d_first, cur);
                throw;
            }
        }
    }

    template <class fwd_it, class t>
    constexpr auto uninitialized_fill(fwd_it first, fwd_it last, t const& value) -> void
    {
        fwd_it cur = first;
        if consteval
        {
            for (; cur != last; ++cur)
            {
                std::construct_at(std::addressof(*cur), value);
            }
        }
        else
        {
            try
            {
                for (; cur != last; ++cur)
                {
                    std::construct_at(std::addressof(*cur), value);
                }
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    template <class fwd_it, class size_t_arg, class t>
    constexpr auto uninitialized_fill_n(fwd_it first, size_t_arg count, t const& value) -> fwd_it
    {
        fwd_it cur = first;
        if consteval
        {
            for (; count > 0; ++cur, --count)
            {
                std::construct_at(std::addressof(*cur), value);
            }
            return cur;
        }
        else
        {
            try
            {
                for (; count > 0; ++cur, --count)
                {
                    std::construct_at(std::addressof(*cur), value);
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    template <class input_it, class fwd_it>
    constexpr auto uninitialized_move(input_it first, input_it last, fwd_it d_first) -> fwd_it
    {
        fwd_it cur = d_first;
        if consteval
        {
            for (; first != last; ++first, ++cur)
            {
                std::construct_at(std::addressof(*cur), std::move(*first));
            }
            return cur;
        }
        else
        {
            try
            {
                for (; first != last; ++first, ++cur)
                {
                    std::construct_at(std::addressof(*cur), std::move(*first));
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(d_first, cur);
                throw;
            }
        }
    }

    template <class input_it, class size_t_arg, class fwd_it>
    constexpr auto uninitialized_move_n(
        input_it first,
        size_t_arg count,
        fwd_it d_first
    ) -> pair<input_it, fwd_it>
    {
        fwd_it cur = d_first;
        if consteval
        {
            for (; count > 0; ++first, ++cur, --count)
            {
                std::construct_at(std::addressof(*cur), std::move(*first));
            }
            return pair<input_it, fwd_it>(first, cur);
        }
        else
        {
            try
            {
                for (; count > 0; ++first, ++cur, --count)
                {
                    std::construct_at(std::addressof(*cur), std::move(*first));
                }
                return pair<input_it, fwd_it>(first, cur);
            }
            catch (...)
            {
                std::destroy(d_first, cur);
                throw;
            }
        }
    }

    template <class fwd_it>
    constexpr auto uninitialized_default_construct(fwd_it first, fwd_it last) -> void
    {
        using val_t = remove_reference_t<decltype(*first)>;
        fwd_it cur = first;
        if consteval
        {
            for (; cur != last; ++cur)
            {
                ::new (static_cast<void*>(std::addressof(*cur))) val_t;
            }
        }
        else
        {
            try
            {
                for (; cur != last; ++cur)
                {
                    ::new (static_cast<void*>(std::addressof(*cur))) val_t;
                }
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    template <class fwd_it, class size_t_arg>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    constexpr auto uninitialized_default_construct_n(fwd_it first, size_t_arg count) -> fwd_it
    {
        using val_t = remove_reference_t<decltype(*first)>;
        fwd_it cur = first;
        if consteval
        {
            for (; count > 0; ++cur, --count)
            {
                ::new (static_cast<void*>(std::addressof(*cur))) val_t;
            }
            return cur;
        }
        else
        {
            try
            {
                for (; count > 0; ++cur, --count)
                {
                    ::new (static_cast<void*>(std::addressof(*cur))) val_t;
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    template <class fwd_it>
    constexpr auto uninitialized_value_construct(fwd_it first, fwd_it last) -> void
    {
        fwd_it cur = first;
        if consteval
        {
            for (; cur != last; ++cur)
            {
                std::construct_at(std::addressof(*cur));
            }
        }
        else
        {
            try
            {
                for (; cur != last; ++cur)
                {
                    std::construct_at(std::addressof(*cur));
                }
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    template <class fwd_it, class size_t_arg>
    constexpr auto uninitialized_value_construct_n(fwd_it first, size_t_arg count) -> fwd_it
    {
        fwd_it cur = first;
        if consteval
        {
            for (; count > 0; ++cur, --count)
            {
                std::construct_at(std::addressof(*cur));
            }
            return cur;
        }
        else
        {
            try
            {
                for (; count > 0; ++cur, --count)
                {
                    std::construct_at(std::addressof(*cur));
                }
                return cur;
            }
            catch (...)
            {
                std::destroy(first, cur);
                throw;
            }
        }
    }

    [[nodiscard]] inline auto align(
        size_t alignment,
        size_t size,
        void*& ptr,
        size_t& space
    ) noexcept -> void*
    {
        if (alignment == 0 || (alignment & (alignment - 1)) != 0 || size > space)
        {
            return nullptr;
        }
        uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
        uintptr_t aligned = (addr + (alignment - 1)) & ~(static_cast<uintptr_t>(alignment) - 1);
        size_t diff = static_cast<size_t>(aligned - addr);
        if (diff > space || size > space - diff)
        {
            return nullptr;
        }
        ptr = reinterpret_cast<void*>(aligned);
        space -= diff;
        return ptr;
    }

    template <size_t n, class t>
    [[nodiscard]] constexpr auto assume_aligned(t* ptr) noexcept -> t*
    {
        return ptr;
    }

    template <class t>
    [[nodiscard]] inline auto start_lifetime_as(void* p) noexcept -> t*
    {
        return std::launder(static_cast<t*>(p));
    }

    template <class t>
    [[nodiscard]] inline auto start_lifetime_as(void const* p) noexcept -> t const*
    {
        return std::launder(static_cast<t const*>(p));
    }

    template <class t>
    [[nodiscard]] inline auto start_lifetime_as_array(void* p, size_t) noexcept -> t*
    {
        return std::launder(static_cast<t*>(p));
    }

    template <class t>
    [[nodiscard]] inline auto start_lifetime_as_array(void const* p, size_t) noexcept -> t const*
    {
        return std::launder(static_cast<t const*>(p));
    }
}

namespace luna::mem_detail
{
    template <class ptr_t, class = void>
    struct ptr_elem_impl
    {
    };

    template <class ptr_t>
    struct ptr_elem_impl<ptr_t, std::void_t<typename ptr_t::element_type>>
    {
        using type = typename ptr_t::element_type;
    };

    template <template <class, class...> class tmpl, class t, class... args>
    struct ptr_elem_impl<tmpl<t, args...>, void>
    {
        using type = t;
    };

    template <class ptr_t, class = void>
    struct ptr_diff_impl
    {
        using type = std::ptrdiff_t;
    };

    template <class ptr_t>
    struct ptr_diff_impl<ptr_t, std::void_t<typename ptr_t::difference_type>>
    {
        using type = typename ptr_t::difference_type;
    };

    template <class ptr_t, class u, class = void>
    struct ptr_rebind_impl;

    template <class ptr_t, class u>
    struct ptr_rebind_impl<ptr_t, u, std::void_t<typename ptr_t::template rebind<u>>>
    {
        using type = typename ptr_t::template rebind<u>;
    };

    template <template <class, class...> class tmpl, class t, class... args, class u>
    struct ptr_rebind_impl<tmpl<t, args...>, u, void>
    {
        using type = tmpl<u, args...>;
    };

    template <class ptr_t, class = void>
    struct has_to_address : std::false_type
    {
    };

    template <class ptr_t>
    struct has_to_address<
        ptr_t,
        std::void_t<decltype(std::declval<ptr_t const&>().operator->())>
    > : std::true_type
    {
    };
}

export namespace std
{
    template <class ptr_t>
    struct pointer_traits
    {
        using pointer = ptr_t;
        using element_type = typename luna::mem_detail::ptr_elem_impl<ptr_t>::type;
        using difference_type = typename luna::mem_detail::ptr_diff_impl<ptr_t>::type;

        template <class u>
        using rebind = typename luna::mem_detail::ptr_rebind_impl<ptr_t, u>::type;

        [[nodiscard]] static constexpr auto pointer_to(
            conditional_t<is_void_v<element_type>, char, element_type>& r
        ) noexcept -> pointer
        {
            return pointer::pointer_to(r);
        }
    };

    template <class t>
    struct pointer_traits<t*>
    {
        using pointer = t*;
        using element_type = t;
        using difference_type = ptrdiff_t;

        template <class u>
        using rebind = u*;

        [[nodiscard]] static constexpr auto pointer_to(
            conditional_t<is_void_v<t>, char, t>& r
        ) noexcept -> pointer
        {
            return std::addressof(r);
        }
    };

    template <class t>
    [[nodiscard]] constexpr auto to_address(t* p) noexcept -> t*
    {
        static_assert(!is_function_v<t>, "to_address cannot take function pointer");
        return p;
    }

    template <class ptr_t>
    [[nodiscard]] constexpr auto to_address(ptr_t const& p) noexcept -> auto
    {
        if constexpr (requires
        {
            pointer_traits<ptr_t>::to_address(p);
        })
        {
            return pointer_traits<ptr_t>::to_address(p);
        }
        else
        {
            return std::to_address(p.operator->());
        }
    }

    template <class ptr_t, class size_t_arg = size_t>
    struct allocation_result
    {
        ptr_t ptr;
        size_t_arg count;
    };

    struct allocator_arg_t
    {
        explicit allocator_arg_t() = default;
    };

    inline constexpr allocator_arg_t allocator_arg = allocator_arg_t();

    template <class t, class alloc_t, class = void>
    struct uses_allocator : false_type
    {
    };

    template <class t, class alloc_t>
    struct uses_allocator<
        t,
        alloc_t,
        void_t<typename t::allocator_type>
    > : bool_constant<is_convertible_v<alloc_t, typename t::allocator_type>>
    {
    };

    template <class t, class alloc_t>
    inline constexpr bool uses_allocator_v = uses_allocator<t, alloc_t>::value;

    template <class t>
    class allocator
    {
      public:

        using value_type = t;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using propagate_on_container_move_assignment = true_type;
        using is_always_equal = true_type;

        constexpr allocator() noexcept = default;
        constexpr allocator(allocator const&) noexcept = default;

        template <class u>
        constexpr allocator(allocator<u> const&) noexcept
        {
        }

        constexpr ~allocator() noexcept = default;

        [[nodiscard]] constexpr auto allocate(size_t n) -> t*
        {
            if (n == 0)
            {
                return nullptr;
            }
            if (n > (~size_t(0)) / sizeof(t))
            {
                std::throw_exception(bad_array_new_length());
            }
            size_t bytes = n * sizeof(t);
            if consteval
            {
                return static_cast<t*>(::operator new(bytes));
            }
            else
            {
                if constexpr (alignof(t) > 16u)
                {
                    return static_cast<t*>(::operator new(bytes, align_val_t(alignof(t))));
                }
                return static_cast<t*>(::operator new(bytes));
            }
        }

        [[nodiscard]] constexpr auto allocate_at_least(size_t n) -> allocation_result<t*, size_t>
        {
            allocation_result<t*, size_t> res;
            res.ptr = allocate(n);
            res.count = n;
            return res;
        }

        constexpr auto deallocate(t* p, size_t = 0) noexcept -> void
        {
            if (p == nullptr)
            {
                return;
            }
            if consteval
            {
                ::operator delete(p);
            }
            else
            {
                if constexpr (alignof(t) > 16u)
                {
                    ::operator delete(p, align_val_t(alignof(t)));
                    return;
                }
                ::operator delete(p);
            }
        }

        template <class u>
        [[nodiscard]] constexpr auto operator==(allocator<u> const&) const noexcept -> bool
        {
            return true;
        }
    };

    template <>
    class allocator<void>
    {
      public:

        using value_type = void;
        using size_type = size_t;
        using difference_type = ptrdiff_t;
        using propagate_on_container_move_assignment = true_type;
        using is_always_equal = true_type;
    };
}

namespace luna::mem_detail
{
    template <class alloc_t, class = void>
    struct alloc_ptr
    {
        using type = typename alloc_t::value_type*;
    };

    template <class alloc_t>
    struct alloc_ptr<alloc_t, std::void_t<typename alloc_t::pointer>>
    {
        using type = typename alloc_t::pointer;
    };

    template <class alloc_t, class ptr_t, class = void>
    struct alloc_const_ptr
    {
        using type = typename std::pointer_traits<ptr_t>::template rebind<
            typename alloc_t::value_type const
        >;
    };

    template <class alloc_t, class ptr_t>
    struct alloc_const_ptr<alloc_t, ptr_t, std::void_t<typename alloc_t::const_pointer>>
    {
        using type = typename alloc_t::const_pointer;
    };

    template <class alloc_t, class ptr_t, class = void>
    struct alloc_void_ptr
    {
        using type = typename std::pointer_traits<ptr_t>::template rebind<void>;
    };

    template <class alloc_t, class ptr_t>
    struct alloc_void_ptr<alloc_t, ptr_t, std::void_t<typename alloc_t::void_pointer>>
    {
        using type = typename alloc_t::void_pointer;
    };

    template <class alloc_t, class ptr_t, class = void>
    struct alloc_const_void_ptr
    {
        using type = typename std::pointer_traits<ptr_t>::template rebind<void const>;
    };

    template <class alloc_t, class ptr_t>
    struct alloc_const_void_ptr<alloc_t, ptr_t, std::void_t<typename alloc_t::const_void_pointer>>
    {
        using type = typename alloc_t::const_void_pointer;
    };

    template <class alloc_t, class ptr_t, class = void>
    struct alloc_diff_type
    {
        using type = typename std::pointer_traits<ptr_t>::difference_type;
    };

    template <class alloc_t, class ptr_t>
    struct alloc_diff_type<alloc_t, ptr_t, std::void_t<typename alloc_t::difference_type>>
    {
        using type = typename alloc_t::difference_type;
    };

    template <class alloc_t, class diff_t, class = void>
    struct alloc_size_type
    {
        using type = std::make_unsigned_t<diff_t>;
    };

    template <class alloc_t, class diff_t>
    struct alloc_size_type<alloc_t, diff_t, std::void_t<typename alloc_t::size_type>>
    {
        using type = typename alloc_t::size_type;
    };

    template <class alloc_t, class = void>
    struct alloc_pocca
    {
        using type = std::false_type;
    };

    template <class alloc_t>
    struct alloc_pocca<
        alloc_t,
        std::void_t<typename alloc_t::propagate_on_container_copy_assignment>
    >
    {
        using type = typename alloc_t::propagate_on_container_copy_assignment;
    };

    template <class alloc_t, class = void>
    struct alloc_pocma
    {
        using type = std::false_type;
    };

    template <class alloc_t>
    struct alloc_pocma<
        alloc_t,
        std::void_t<typename alloc_t::propagate_on_container_move_assignment>
    >
    {
        using type = typename alloc_t::propagate_on_container_move_assignment;
    };

    template <class alloc_t, class = void>
    struct alloc_pocs
    {
        using type = std::false_type;
    };

    template <class alloc_t>
    struct alloc_pocs<
        alloc_t,
        std::void_t<typename alloc_t::propagate_on_container_swap>
    >
    {
        using type = typename alloc_t::propagate_on_container_swap;
    };

    template <class alloc_t, class = void>
    struct alloc_always_eq
    {
        using type = typename std::is_empty<alloc_t>::type;
    };

    template <class alloc_t>
    struct alloc_always_eq<alloc_t, std::void_t<typename alloc_t::is_always_equal>>
    {
        using type = typename alloc_t::is_always_equal;
    };

    template <class alloc_t, class u, class = void>
    struct alloc_rebind_impl;

    template <class alloc_t, class u>
    struct alloc_rebind_impl<alloc_t, u, std::void_t<typename alloc_t::template rebind<u>::other>>
    {
        using type = typename alloc_t::template rebind<u>::other;
    };

    template <template <class, class...> class tmpl, class t, class... args, class u>
    struct alloc_rebind_impl<tmpl<t, args...>, u, void>
    {
        using type = tmpl<u, args...>;
    };
}

export namespace std
{
    template <class alloc_t>
    struct allocator_traits
    {
        using allocator_type = alloc_t;
        using value_type = typename alloc_t::value_type;
        using pointer = typename luna::mem_detail::alloc_ptr<alloc_t>::type;
        using const_pointer = typename luna::mem_detail::alloc_const_ptr<alloc_t, pointer>::type;
        using void_pointer = typename luna::mem_detail::alloc_void_ptr<alloc_t, pointer>::type;
        using const_void_pointer = typename luna::mem_detail::alloc_const_void_ptr<alloc_t, pointer>::type;
        using difference_type = typename luna::mem_detail::alloc_diff_type<alloc_t, pointer>::type;
        using size_type = typename luna::mem_detail::alloc_size_type<alloc_t, difference_type>::type;
        using propagate_on_container_copy_assignment = typename luna::mem_detail::alloc_pocca<alloc_t>::type;
        using propagate_on_container_move_assignment = typename luna::mem_detail::alloc_pocma<alloc_t>::type;
        using propagate_on_container_swap = typename luna::mem_detail::alloc_pocs<alloc_t>::type;
        using is_always_equal = typename luna::mem_detail::alloc_always_eq<alloc_t>::type;

        template <class u>
        using rebind_alloc = typename luna::mem_detail::alloc_rebind_impl<alloc_t, u>::type;

        template <class u>
        using rebind_traits = allocator_traits<rebind_alloc<u>>;

        [[nodiscard]] static constexpr auto allocate(alloc_t& a, size_type n) -> pointer
        {
            return a.allocate(n);
        }

        [[nodiscard]] static constexpr auto allocate(
            alloc_t& a,
            size_type n,
            const_void_pointer hint
        ) -> pointer
        {
            if constexpr (requires
            {
                a.allocate(n, hint);
            })
            {
                return a.allocate(n, hint);
            }
            else
            {
                return a.allocate(n);
            }
        }

        [[nodiscard]] static constexpr auto allocate_at_least(
            alloc_t& a,
            size_type n
        ) -> allocation_result<pointer, size_type>
        {
            if constexpr (requires
            {
                a.allocate_at_least(n);
            })
            {
                return a.allocate_at_least(n);
            }
            else
            {
                allocation_result<pointer, size_type> res;
                res.ptr = a.allocate(n);
                res.count = n;
                return res;
            }
        }

        static constexpr auto deallocate(alloc_t& a, pointer p, size_type n) noexcept -> void
        {
            a.deallocate(p, n);
        }

        template <class t, class... args>
        static constexpr auto construct(alloc_t& a, t* p, args&&... ar) -> void
        {
            if constexpr (requires
            {
                a.construct(p, std::forward<args>(ar)...);
            })
            {
                a.construct(p, std::forward<args>(ar)...);
            }
            else
            {
                std::construct_at(p, std::forward<args>(ar)...);
            }
        }

        template <class t>
        static constexpr auto destroy(alloc_t& a, t* p) noexcept -> void
        {
            if constexpr (requires
            {
                a.destroy(p);
            })
            {
                a.destroy(p);
            }
            else
            {
                std::destroy_at(p);
            }
        }

        [[nodiscard]] static constexpr auto max_size(alloc_t const& a) noexcept -> size_type
        {
            if constexpr (requires
            {
                a.max_size();
            })
            {
                return a.max_size();
            }
            else
            {
                return static_cast<size_type>(~size_type(0)) / sizeof(value_type);
            }
        }

        // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
        [[nodiscard]] static constexpr auto select_on_container_copy_construction(
            alloc_t const& a
        ) -> alloc_t
        {
            if constexpr (requires
            {
                a.select_on_container_copy_construction();
            })
            {
                return a.select_on_container_copy_construction();
            }
            else
            {
                return a;
            }
        }
    };

    template <class t, class alloc_t, class... args>
    [[nodiscard]] constexpr auto make_obj_using_allocator(alloc_t const& a, args&&... ar) -> t
    {
        if constexpr (!uses_allocator_v<t, alloc_t>)
        {
            return t(std::forward<args>(ar)...);
        }
        else if constexpr (is_constructible_v<t, allocator_arg_t, alloc_t const&, args...>)
        {
            return t(allocator_arg, a, std::forward<args>(ar)...);
        }
        else
        {
            return t(std::forward<args>(ar)..., a);
        }
    }

    template <class t, class alloc_t, class... args>
    // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
    constexpr auto uninitialized_construct_using_allocator(
        t* p,
        alloc_t const& a,
        args&&... ar
    ) -> t*
    {
        if constexpr (!uses_allocator_v<t, alloc_t>)
        {
            return std::construct_at(p, std::forward<args>(ar)...);
        }
        else if constexpr (is_constructible_v<t, allocator_arg_t, alloc_t const&, args...>)
        {
            return std::construct_at(p, allocator_arg, a, std::forward<args>(ar)...);
        }
        else
        {
            return std::construct_at(p, std::forward<args>(ar)..., a);
        }
    }

    template <class outer_alloc, class... inner_allocs>
    class scoped_allocator_adaptor : public outer_alloc
    {
      public:

        using outer_allocator_type = outer_alloc;
        using inner_allocator_type = scoped_allocator_adaptor<outer_alloc>;
        using value_type = typename allocator_traits<outer_alloc>::value_type;
        using size_type = typename allocator_traits<outer_alloc>::size_type;
        using difference_type = typename allocator_traits<outer_alloc>::difference_type;
        using pointer = typename allocator_traits<outer_alloc>::pointer;
        using const_pointer = typename allocator_traits<outer_alloc>::const_pointer;
        using void_pointer = typename allocator_traits<outer_alloc>::void_pointer;
        using const_void_pointer = typename allocator_traits<outer_alloc>::const_void_pointer;
        using propagate_on_container_copy_assignment =
            typename allocator_traits<outer_alloc>::propagate_on_container_copy_assignment;
        using propagate_on_container_move_assignment =
            typename allocator_traits<outer_alloc>::propagate_on_container_move_assignment;
        using propagate_on_container_swap =
            typename allocator_traits<outer_alloc>::propagate_on_container_swap;
        using is_always_equal = typename allocator_traits<outer_alloc>::is_always_equal;

        template <class u>
        struct rebind
        {
            using other = scoped_allocator_adaptor<
                typename allocator_traits<outer_alloc>::template rebind_alloc<u>,
                inner_allocs...
            >;
        };

        constexpr scoped_allocator_adaptor() = default;

        constexpr scoped_allocator_adaptor(outer_alloc const& outer) noexcept
            : outer_alloc(outer)
        {
        }

        constexpr scoped_allocator_adaptor(scoped_allocator_adaptor const&) = default;
        constexpr scoped_allocator_adaptor(scoped_allocator_adaptor&&) = default;

        template <class outer2>
            requires is_constructible_v<outer_alloc, outer2 const&>
        constexpr scoped_allocator_adaptor(
            scoped_allocator_adaptor<outer2, inner_allocs...> const& other
        ) noexcept
            : outer_alloc(other.outer_allocator())
        {
        }

        [[nodiscard]] constexpr auto outer_allocator() noexcept -> outer_allocator_type&
        {
            return *this;
        }

        [[nodiscard]] constexpr auto outer_allocator() const noexcept -> outer_allocator_type const&
        {
            return *this;
        }

        [[nodiscard]] constexpr auto inner_allocator() noexcept -> inner_allocator_type&
        {
            return *this;
        }

        [[nodiscard]] constexpr auto inner_allocator() const noexcept -> inner_allocator_type const&
        {
            return *this;
        }

        [[nodiscard]] constexpr auto allocate(size_type n) -> pointer
        {
            return allocator_traits<outer_alloc>::allocate(outer_allocator(), n);
        }

        constexpr auto deallocate(pointer p, size_type n) noexcept -> void
        {
            allocator_traits<outer_alloc>::deallocate(outer_allocator(), p, n);
        }

        template <class t, class... args>
        constexpr auto construct(t* p, args&&... ar) -> void
        {
            std::uninitialized_construct_using_allocator(p, inner_allocator(), std::forward<args>(ar)...);
        }

        template <class t>
        constexpr auto destroy(t* p) noexcept -> void
        {
            allocator_traits<outer_alloc>::destroy(outer_allocator(), p);
        }

        // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
        [[nodiscard]] constexpr auto select_on_container_copy_construction() const -> scoped_allocator_adaptor
        {
            return scoped_allocator_adaptor(
                allocator_traits<outer_alloc>::select_on_container_copy_construction(outer_allocator())
            );
        }
    };

    template <class t>
    struct default_delete
    {
        constexpr default_delete() noexcept = default;

        template <class u>
            requires is_convertible_v<u*, t*>
        constexpr default_delete(default_delete<u> const&) noexcept
        {
        }

        constexpr auto operator()(t* ptr) const noexcept -> void
        {
            delete ptr;
        }
    };

    template <class t>
    struct default_delete<t[]>
    {
        constexpr default_delete() noexcept = default;

        template <class u>
            requires is_convertible_v<u (*)[], t (*)[]>
        constexpr default_delete(default_delete<u[]> const&) noexcept
        {
        }

        template <class u>
            requires is_convertible_v<u (*)[], t (*)[]>
        constexpr auto operator()(u* ptr) const noexcept -> void
        {
            delete[] ptr;
        }
    };

    template <class t, class deleter_t = default_delete<t>>
    class unique_ptr
    {
      public:

        using element_type = t;
        using deleter_type = deleter_t;
        using pointer = t*;

        constexpr unique_ptr() noexcept = default;

        constexpr unique_ptr(nullptr_t) noexcept
        {
        }

        explicit constexpr unique_ptr(pointer p) noexcept
            : ptr_(p)
        {
        }

        constexpr unique_ptr(pointer p, deleter_t const& d) noexcept
            : ptr_(p)
            , del_(d)
        {
        }

        constexpr unique_ptr(pointer p, deleter_t&& d) noexcept
            requires (!is_reference_v<deleter_t>)
            : ptr_(p)
            , del_(std::move(d))
        {
        }

        unique_ptr(unique_ptr const&) = delete;
        auto operator=(unique_ptr const&) -> unique_ptr& = delete;

        constexpr unique_ptr(unique_ptr&& other) noexcept
            : ptr_(other.release())
            , del_(std::forward<deleter_t>(other.del_))
        {
        }

        template <class u, class e>
            requires is_convertible_v<u*, t*> && (!is_array_v<u>) && is_convertible_v<e, deleter_t>
        constexpr unique_ptr(unique_ptr<u, e>&& other) noexcept
            : ptr_(other.release())
            , del_(std::forward<e>(other.get_deleter()))
        {
        }

        constexpr ~unique_ptr() noexcept
        {
            reset();
        }

        constexpr auto operator=(unique_ptr&& other) noexcept -> unique_ptr&
        {
            if (this != &other)
            {
                reset(other.release());
                del_ = std::forward<deleter_t>(other.del_);
            }
            return *this;
        }

        template <class u, class e>
            requires is_convertible_v<u*, t*> && (!is_array_v<u>) && is_assignable_v<deleter_t&, e&&>
        constexpr auto operator=(unique_ptr<u, e>&& other) noexcept -> unique_ptr&
        {
            reset(other.release());
            del_ = std::forward<e>(other.get_deleter());
            return *this;
        }

        constexpr auto operator=(nullptr_t) noexcept -> unique_ptr&
        {
            reset();
            return *this;
        }

        [[nodiscard]] constexpr auto release() noexcept -> pointer
        {
            pointer old = ptr_;
            ptr_ = nullptr;
            return old;
        }

        constexpr auto reset(pointer p = nullptr) noexcept -> void
        {
            pointer old = ptr_;
            ptr_ = p;
            if (old != nullptr)
            {
                del_(old);
            }
        }

        constexpr auto swap(unique_ptr& other) noexcept -> void
        {
            std::swap(ptr_, other.ptr_);
            std::swap(del_, other.del_);
        }

        [[nodiscard]] constexpr auto get() const noexcept -> pointer
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto get_deleter() noexcept -> deleter_t&
        {
            return del_;
        }

        [[nodiscard]] constexpr auto get_deleter() const noexcept -> deleter_t const&
        {
            return del_;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr auto operator*() const noexcept -> add_lvalue_reference_t<t>
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> pointer
        {
            return ptr_;
        }

      private:

        pointer ptr_ = nullptr;
        [[no_unique_address]] deleter_t del_;
    };

    template <class t, class deleter_t>
    class unique_ptr<t[], deleter_t>
    {
      public:

        using element_type = t;
        using deleter_type = deleter_t;
        using pointer = t*;

        constexpr unique_ptr() noexcept = default;

        constexpr unique_ptr(nullptr_t) noexcept
        {
        }

        explicit constexpr unique_ptr(pointer p) noexcept
            : ptr_(p)
        {
        }

        constexpr unique_ptr(pointer p, deleter_t const& d) noexcept
            : ptr_(p)
            , del_(d)
        {
        }

        constexpr unique_ptr(pointer p, deleter_t&& d) noexcept
            requires (!is_reference_v<deleter_t>)
            : ptr_(p)
            , del_(std::move(d))
        {
        }

        unique_ptr(unique_ptr const&) = delete;
        auto operator=(unique_ptr const&) -> unique_ptr& = delete;

        constexpr unique_ptr(unique_ptr&& other) noexcept
            : ptr_(other.release())
            , del_(std::forward<deleter_t>(other.del_))
        {
        }

        constexpr ~unique_ptr() noexcept
        {
            reset();
        }

        constexpr auto operator=(unique_ptr&& other) noexcept -> unique_ptr&
        {
            if (this != &other)
            {
                reset(other.release());
                del_ = std::forward<deleter_t>(other.del_);
            }
            return *this;
        }

        constexpr auto operator=(nullptr_t) noexcept -> unique_ptr&
        {
            reset();
            return *this;
        }

        [[nodiscard]] constexpr auto release() noexcept -> pointer
        {
            pointer old = ptr_;
            ptr_ = nullptr;
            return old;
        }

        constexpr auto reset(pointer p = nullptr) noexcept -> void
        {
            pointer old = ptr_;
            ptr_ = p;
            if (old != nullptr)
            {
                del_(old);
            }
        }

        constexpr auto swap(unique_ptr& other) noexcept -> void
        {
            std::swap(ptr_, other.ptr_);
            std::swap(del_, other.del_);
        }

        [[nodiscard]] constexpr auto get() const noexcept -> pointer
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto get_deleter() noexcept -> deleter_t&
        {
            return del_;
        }

        [[nodiscard]] constexpr auto get_deleter() const noexcept -> deleter_t const&
        {
            return del_;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr auto operator[](size_t i) const -> t&
        {
            return ptr_[i];
        }

      private:

        pointer ptr_ = nullptr;
        [[no_unique_address]] deleter_t del_;
    };

    template <class t, class d>
    constexpr auto swap(unique_ptr<t, d>& a, unique_ptr<t, d>& b) noexcept -> void
    {
        a.swap(b);
    }

    template <class t1, class d1, class t2, class d2>
    [[nodiscard]] constexpr auto operator==(
        unique_ptr<t1, d1> const& a,
        unique_ptr<t2, d2> const& b
    ) -> bool
    {
        return a.get() == b.get();
    }

    template <class t, class d>
    [[nodiscard]] constexpr auto operator==(unique_ptr<t, d> const& a, nullptr_t) noexcept -> bool
    {
        return !a;
    }

    template <class t1, class d1, class t2, class d2>
    [[nodiscard]] constexpr auto operator<=>(
        unique_ptr<t1, d1> const& a,
        unique_ptr<t2, d2> const& b
    )
    {
        return a.get() <=> b.get();
    }

    template <class t, class d>
    [[nodiscard]] constexpr auto operator<=>(unique_ptr<t, d> const& a, nullptr_t)
    {
        return a.get() <=> static_cast<typename unique_ptr<t, d>::pointer>(nullptr);
    }

    template <class t, class... args>
        requires (!is_array_v<t>)
    [[nodiscard]] constexpr auto make_unique(args&&... a) -> unique_ptr<t>
    {
        return unique_ptr<t>(new t(std::forward<args>(a)...));
    }

    template <class t>
        requires is_unbounded_array_v<t>
    [[nodiscard]] constexpr auto make_unique(size_t n) -> unique_ptr<t>
    {
        return unique_ptr<t>(new remove_extent_t<t>[n]());
    }

    template <class t>
        requires (!is_array_v<t>)
    [[nodiscard]] constexpr auto make_unique_for_overwrite() -> unique_ptr<t>
    {
        return unique_ptr<t>(new t);
    }

    template <class t>
        requires is_unbounded_array_v<t>
    [[nodiscard]] constexpr auto make_unique_for_overwrite(size_t n) -> unique_ptr<t>
    {
        return unique_ptr<t>(new remove_extent_t<t>[n]);
    }
}

namespace luna::mem_detail
{
    struct sp_ctrl_base
    {
        std::uint64_t strong = 1ull;
        std::uint64_t weak = 1ull;

        constexpr sp_ctrl_base() noexcept = default;
        virtual ~sp_ctrl_base() noexcept = default;
        virtual void dispose() noexcept = 0;
        virtual void destroy_self() noexcept = 0;

        auto add_ref() noexcept -> void
        {
            __atomic_add_fetch(&strong, 1ull, __ATOMIC_RELAXED);
        }

        auto add_weak() noexcept -> void
        {
            __atomic_add_fetch(&weak, 1ull, __ATOMIC_RELAXED);
        }

        auto try_add_ref() noexcept -> bool
        {
            std::uint64_t cur = __atomic_load_n(&strong, __ATOMIC_RELAXED);
            while (cur != 0ull)
            {
                std::uint64_t next = cur + 1ull;
                if (__atomic_compare_exchange(
                    &strong,
                    &cur,
                    &next,
                    true,
                    __ATOMIC_ACQ_REL,
                    __ATOMIC_RELAXED
                ))
                {
                    return true;
                }
            }
            return false;
        }

        auto release_ref() noexcept -> void
        {
            if (__atomic_sub_fetch(&strong, 1ull, __ATOMIC_ACQ_REL) == 0ull)
            {
                dispose();
                release_weak();
            }
        }

        auto release_weak() noexcept -> void
        {
            if (__atomic_sub_fetch(&weak, 1ull, __ATOMIC_ACQ_REL) == 0ull)
            {
                destroy_self();
            }
        }
    };

    template <class ptr_t, class deleter_t, class alloc_t>
    struct sp_ctrl_ptr final : sp_ctrl_base
    {
        ptr_t ptr;
        [[no_unique_address]] deleter_t del;
        [[no_unique_address]] alloc_t alloc;

        sp_ctrl_ptr(ptr_t p, deleter_t d, alloc_t a) noexcept
            : ptr(p)
            , del(std::move(d))
            , alloc(std::move(a))
        {
        }

        auto dispose() noexcept -> void override
        {
            del(ptr);
        }

        auto destroy_self() noexcept -> void override
        {
            using self_alloc_t = typename std::allocator_traits<alloc_t>::template rebind_alloc<sp_ctrl_ptr>;
            self_alloc_t sa(alloc);
            this->~sp_ctrl_ptr();
            std::allocator_traits<self_alloc_t>::deallocate(sa, this, 1);
        }
    };

    template <class t, class alloc_t>
    struct sp_ctrl_inplace final : sp_ctrl_base
    {
        [[no_unique_address]] alloc_t alloc;
        alignas(t) unsigned char storage[sizeof(t)];

        template <class... args>
        explicit sp_ctrl_inplace(alloc_t a, args&&... ar)
            : alloc(std::move(a))
        {
            for (std::size_t i = 0; i < sizeof(t); ++i)
            {
                storage[i] = 0;
            }
            std::construct_at(get_ptr(), std::forward<args>(ar)...);
        }

        [[nodiscard]] auto get_ptr() noexcept -> t*
        {
            return std::launder(reinterpret_cast<t*>(storage));
        }

        auto dispose() noexcept -> void override
        {
            std::destroy_at(get_ptr());
        }

        auto destroy_self() noexcept -> void override
        {
            using self_alloc_t = typename std::allocator_traits<alloc_t>::template rebind_alloc<sp_ctrl_inplace>;
            self_alloc_t sa(alloc);
            this->~sp_ctrl_inplace();
            std::allocator_traits<self_alloc_t>::deallocate(sa, this, 1);
        }
    };
}

export namespace std
{
    template <class t>
    class weak_ptr;

    template <class t>
    class enable_shared_from_this;

    template <class t>
    class shared_ptr
    {
      public:

        using element_type = remove_extent_t<t>;
        using weak_type = weak_ptr<t>;

        constexpr shared_ptr() noexcept = default;
        constexpr shared_ptr(nullptr_t) noexcept
        {
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        explicit shared_ptr(u* p)
            : shared_ptr(p, default_delete<t>(), allocator<u>())
        {
        }

        template <class u, class deleter_t>
            requires is_convertible_v<u*, element_type*>
        shared_ptr(u* p, deleter_t d)
            : shared_ptr(p, std::move(d), allocator<u>())
        {
        }

        template <class u, class deleter_t, class alloc_t>
            requires is_convertible_v<u*, element_type*>
        shared_ptr(u* p, deleter_t d, alloc_t a)
        {
            using ctrl_t = luna::mem_detail::sp_ctrl_ptr<u*, deleter_t, alloc_t>;
            using ctrl_alloc_t = typename allocator_traits<alloc_t>::template rebind_alloc<ctrl_t>;
            ctrl_alloc_t ca(a);
            ctrl_t* mem = allocator_traits<ctrl_alloc_t>::allocate(ca, 1);
            try
            {
                std::construct_at(mem, p, std::move(d), std::move(a));
            }
            catch (...)
            {
                allocator_traits<ctrl_alloc_t>::deallocate(ca, mem, 1);
                d(p);
                throw;
            }
            ptr_ = p;
            cb_ = mem;
            init_enable_shared(p);
        }

        shared_ptr(shared_ptr const& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_ref();
            }
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        shared_ptr(shared_ptr<u> const& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_ref();
            }
        }

        template <class u>
        shared_ptr(shared_ptr<u> const& other, element_type* ptr) noexcept
            : ptr_(ptr)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_ref();
            }
        }

        shared_ptr(shared_ptr&& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            other.ptr_ = nullptr;
            other.cb_ = nullptr;
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        shared_ptr(shared_ptr<u>&& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            other.ptr_ = nullptr;
            other.cb_ = nullptr;
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        explicit shared_ptr(weak_ptr<u> const& w)
        {
            shared_ptr<u> locked = w.lock();
            if (!locked)
            {
                std::throw_exception(bad_alloc());
            }
            ptr_ = locked.ptr_;
            cb_ = locked.cb_;
            locked.ptr_ = nullptr;
            locked.cb_ = nullptr;
        }

        template <class u, class d>
            requires is_convertible_v<typename unique_ptr<u, d>::pointer, element_type*>
        shared_ptr(unique_ptr<u, d>&& u_ptr)
            : shared_ptr(u_ptr.get(), std::move(u_ptr.get_deleter()))
        {
            (void)u_ptr.release();
        }

        ~shared_ptr() noexcept
        {
            if (cb_ != nullptr)
            {
                cb_->release_ref();
            }
        }

        auto operator=(shared_ptr const& other) noexcept -> shared_ptr&
        {
            shared_ptr(other).swap(*this);
            return *this;
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        auto operator=(shared_ptr<u> const& other) noexcept -> shared_ptr&
        {
            shared_ptr(other).swap(*this);
            return *this;
        }

        auto operator=(shared_ptr&& other) noexcept -> shared_ptr&
        {
            shared_ptr(std::move(other)).swap(*this);
            return *this;
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        auto operator=(shared_ptr<u>&& other) noexcept -> shared_ptr&
        {
            shared_ptr(std::move(other)).swap(*this);
            return *this;
        }

        auto reset() noexcept -> void
        {
            shared_ptr().swap(*this);
        }

        template <class u>
        auto reset(u* p) -> void
        {
            shared_ptr(p).swap(*this);
        }

        template <class u, class d>
        auto reset(u* p, d del) -> void
        {
            shared_ptr(p, std::move(del)).swap(*this);
        }

        template <class u, class d, class a>
        auto reset(u* p, d del, a alloc) -> void
        {
            shared_ptr(p, std::move(del), std::move(alloc)).swap(*this);
        }

        auto swap(shared_ptr& other) noexcept -> void
        {
            std::swap(ptr_, other.ptr_);
            std::swap(cb_, other.cb_);
        }

        [[nodiscard]] auto get() const noexcept -> element_type*
        {
            return ptr_;
        }

        [[nodiscard]] auto operator*() const noexcept -> element_type&
        {
            return *ptr_;
        }

        [[nodiscard]] auto operator->() const noexcept -> element_type*
        {
            return ptr_;
        }

        [[nodiscard]] auto use_count() const noexcept -> long
        {
            if (cb_ == nullptr)
            {
                return 0;
            }
            return static_cast<long>(__atomic_load_n(&cb_->strong, __ATOMIC_ACQUIRE));
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        template <class u>
        [[nodiscard]] auto owner_before(shared_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ < other.cb_;
        }

        template <class u>
        [[nodiscard]] auto owner_before(weak_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ < other.cb_;
        }

        [[nodiscard]] auto owner_hash() const noexcept -> size_t
        {
            return reinterpret_cast<uintptr_t>(cb_);
        }

        template <class u>
        [[nodiscard]] auto owner_equal(shared_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ == other.cb_;
        }

        template <class u>
        [[nodiscard]] auto owner_equal(weak_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ == other.cb_;
        }

      private:

        template <class u>
        auto init_enable_shared(u* p) noexcept -> void
        {
            if constexpr (is_convertible_v<u*, enable_shared_from_this<remove_cv_t<u>>*>)
            {
                if (p != nullptr && p->weak_this_.expired())
                {
                    p->weak_this_ = shared_ptr<remove_cv_t<u>>(*this, const_cast<remove_cv_t<u>*>(p));
                }
            }
        }

        template <class>
        friend class shared_ptr;
        template <class>
        friend class weak_ptr;
        template <class u, class alloc_t, class... args>
        friend shared_ptr<u> allocate_shared(alloc_t const& a, args&&... ar);

        element_type* ptr_ = nullptr;
        luna::mem_detail::sp_ctrl_base* cb_ = nullptr;
    };

    template <class t>
    class weak_ptr
    {
      public:

        using element_type = remove_extent_t<t>;

        constexpr weak_ptr() noexcept = default;

        weak_ptr(weak_ptr const& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_weak();
            }
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        weak_ptr(weak_ptr<u> const& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_weak();
            }
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        weak_ptr(shared_ptr<u> const& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            if (cb_ != nullptr)
            {
                cb_->add_weak();
            }
        }

        weak_ptr(weak_ptr&& other) noexcept
            : ptr_(other.ptr_)
            , cb_(other.cb_)
        {
            other.ptr_ = nullptr;
            other.cb_ = nullptr;
        }

        ~weak_ptr() noexcept
        {
            if (cb_ != nullptr)
            {
                cb_->release_weak();
            }
        }

        auto operator=(weak_ptr const& other) noexcept -> weak_ptr&
        {
            weak_ptr(other).swap(*this);
            return *this;
        }

        template <class u>
            requires is_convertible_v<u*, element_type*>
        auto operator=(shared_ptr<u> const& other) noexcept -> weak_ptr&
        {
            weak_ptr(other).swap(*this);
            return *this;
        }

        auto operator=(weak_ptr&& other) noexcept -> weak_ptr&
        {
            weak_ptr(std::move(other)).swap(*this);
            return *this;
        }

        auto reset() noexcept -> void
        {
            weak_ptr().swap(*this);
        }

        auto swap(weak_ptr& other) noexcept -> void
        {
            std::swap(ptr_, other.ptr_);
            std::swap(cb_, other.cb_);
        }

        [[nodiscard]] auto use_count() const noexcept -> long
        {
            if (cb_ == nullptr)
            {
                return 0;
            }
            return static_cast<long>(__atomic_load_n(&cb_->strong, __ATOMIC_ACQUIRE));
        }

        [[nodiscard]] auto expired() const noexcept -> bool
        {
            return use_count() == 0;
        }

        [[nodiscard]] auto lock() const noexcept -> shared_ptr<t>
        {
            shared_ptr<t> out;
            if (cb_ != nullptr && cb_->try_add_ref())
            {
                out.ptr_ = ptr_;
                out.cb_ = cb_;
            }
            return out;
        }

        template <class u>
        [[nodiscard]] auto owner_before(shared_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ < other.cb_;
        }

        template <class u>
        [[nodiscard]] auto owner_before(weak_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ < other.cb_;
        }

        [[nodiscard]] auto owner_hash() const noexcept -> size_t
        {
            return reinterpret_cast<uintptr_t>(cb_);
        }

        template <class u>
        [[nodiscard]] auto owner_equal(shared_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ == other.cb_;
        }

        template <class u>
        [[nodiscard]] auto owner_equal(weak_ptr<u> const& other) const noexcept -> bool
        {
            return cb_ == other.cb_;
        }

      private:

        template <class>
        friend class shared_ptr;
        template <class>
        friend class weak_ptr;

        element_type* ptr_ = nullptr;
        luna::mem_detail::sp_ctrl_base* cb_ = nullptr;
    };

    template <class t>
    class enable_shared_from_this
    {
      public:

        [[nodiscard]] auto shared_from_this() -> shared_ptr<t>
        {
            return shared_ptr<t>(weak_this_);
        }

        [[nodiscard]] auto shared_from_this() const -> shared_ptr<t const>
        {
            return shared_ptr<t const>(weak_this_);
        }

        [[nodiscard]] auto weak_from_this() noexcept -> weak_ptr<t>
        {
            return weak_this_;
        }

        [[nodiscard]] auto weak_from_this() const noexcept -> weak_ptr<t const>
        {
            return weak_this_;
        }

      protected:

        constexpr enable_shared_from_this() noexcept = default;
        constexpr enable_shared_from_this(enable_shared_from_this const&) noexcept = default;
        auto operator=(enable_shared_from_this const&) noexcept -> enable_shared_from_this& = default;
        ~enable_shared_from_this() noexcept = default;

      private:

        template <class>
        friend class shared_ptr;

        mutable weak_ptr<t> weak_this_;
    };

    template <class t, class alloc_t, class... args>
    [[nodiscard]] auto allocate_shared(alloc_t const& a, args&&... ar) -> shared_ptr<t>
    {
        using ctrl_t = luna::mem_detail::sp_ctrl_inplace<t, alloc_t>;
        using ctrl_alloc_t = typename allocator_traits<alloc_t>::template rebind_alloc<ctrl_t>;
        ctrl_alloc_t ca(a);
        ctrl_t* mem = allocator_traits<ctrl_alloc_t>::allocate(ca, 1);
        try
        {
            std::construct_at(mem, a, std::forward<args>(ar)...);
        }
        catch (...)
        {
            allocator_traits<ctrl_alloc_t>::deallocate(ca, mem, 1);
            throw;
        }
        shared_ptr<t> out;
        out.ptr_ = mem->get_ptr();
        out.cb_ = mem;
        out.init_enable_shared(out.ptr_);
        return out;
    }

    template <class t, class... args>
    [[nodiscard]] auto make_shared(args&&... ar) -> shared_ptr<t>
    {
        return std::allocate_shared<t>(allocator<t>(), std::forward<args>(ar)...);
    }

    template <class t>
    [[nodiscard]] auto make_shared_for_overwrite() -> shared_ptr<t>
    {
        return std::make_shared<t>();
    }

    template <class t, class alloc_t>
    [[nodiscard]] auto allocate_shared_for_overwrite(alloc_t const& a) -> shared_ptr<t>
    {
        return std::allocate_shared<t>(a);
    }

    template <class t, class u>
    [[nodiscard]] auto static_pointer_cast(shared_ptr<u> const& r) noexcept -> shared_ptr<t>
    {
        auto* p = static_cast<typename shared_ptr<t>::element_type*>(r.get());
        return shared_ptr<t>(r, p);
    }

    template <class t, class u>
    [[nodiscard]] auto const_pointer_cast(shared_ptr<u> const& r) noexcept -> shared_ptr<t>
    {
        auto* p = const_cast<typename shared_ptr<t>::element_type*>(r.get());
        return shared_ptr<t>(r, p);
    }

    template <class t, class u>
    [[nodiscard]] auto reinterpret_pointer_cast(shared_ptr<u> const& r) noexcept -> shared_ptr<t>
    {
        auto* p = reinterpret_cast<typename shared_ptr<t>::element_type*>(r.get());
        return shared_ptr<t>(r, p);
    }

    template <class t, class u>
    [[nodiscard]] auto dynamic_pointer_cast(shared_ptr<u> const& r) noexcept -> shared_ptr<t>
    {
        if (auto* p = dynamic_cast<typename shared_ptr<t>::element_type*>(r.get()))
        {
            return shared_ptr<t>(r, p);
        }
        return shared_ptr<t>();
    }

    template <class t1, class t2>
    [[nodiscard]] auto operator==(shared_ptr<t1> const& a, shared_ptr<t2> const& b) noexcept -> bool
    {
        return a.get() == b.get();
    }

    template <class t>
    [[nodiscard]] auto operator==(shared_ptr<t> const& a, nullptr_t) noexcept -> bool
    {
        return !a;
    }

    template <class t1, class t2>
    [[nodiscard]] auto operator<=>(shared_ptr<t1> const& a, shared_ptr<t2> const& b) noexcept
    {
        return a.get() <=> b.get();
    }

    template <class t>
    [[nodiscard]] auto operator<=>(shared_ptr<t> const& a, nullptr_t) noexcept
    {
        return a.get() <=> static_cast<typename shared_ptr<t>::element_type*>(nullptr);
    }

    template <class t>
    auto swap(shared_ptr<t>& a, shared_ptr<t>& b) noexcept -> void
    {
        a.swap(b);
    }

    template <class t>
    auto swap(weak_ptr<t>& a, weak_ptr<t>& b) noexcept -> void
    {
        a.swap(b);
    }

    template <class t = void>
    struct owner_less;

    template <class t>
    struct owner_less<shared_ptr<t>>
    {
        [[nodiscard]] auto operator()(
            shared_ptr<t> const& a,
            shared_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }

        [[nodiscard]] auto operator()(
            shared_ptr<t> const& a,
            weak_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }

        [[nodiscard]] auto operator()(
            weak_ptr<t> const& a,
            shared_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }
    };

    template <class t>
    struct owner_less<weak_ptr<t>>
    {
        [[nodiscard]] auto operator()(
            weak_ptr<t> const& a,
            weak_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }

        [[nodiscard]] auto operator()(
            shared_ptr<t> const& a,
            weak_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }

        [[nodiscard]] auto operator()(
            weak_ptr<t> const& a,
            shared_ptr<t> const& b
        ) const noexcept -> bool
        {
            return a.owner_before(b);
        }
    };

    template <>
    struct owner_less<void>
    {
        using is_transparent = void;

        template <class t, class u>
        [[nodiscard]] auto operator()(t const& a, u const& b) const noexcept -> bool
        {
            return a.owner_before(b);
        }
    };

    struct owner_hash
    {
        using is_transparent = void;

        template <class t>
        [[nodiscard]] auto operator()(t const& a) const noexcept -> size_t
        {
            return a.owner_hash();
        }
    };

    struct owner_equal
    {
        using is_transparent = void;

        template <class t, class u>
        [[nodiscard]] auto operator()(t const& a, u const& b) const noexcept -> bool
        {
            return a.owner_equal(b);
        }
    };

    template <class smart_t, class ptr_t>
    class out_ptr_t
    {
      public:

        explicit out_ptr_t(smart_t& s) noexcept
            : smart_(s)
        {
        }

        out_ptr_t(out_ptr_t const&) = delete;

        ~out_ptr_t() noexcept
        {
            if (raw_ != nullptr)
            {
                smart_.reset(static_cast<typename smart_t::element_type*>(raw_));
            }
            else
            {
                smart_.reset();
            }
        }

        [[nodiscard]] operator ptr_t*() noexcept
        {
            return &raw_;
        }

      private:

        smart_t& smart_;
        ptr_t raw_ = nullptr;
    };

    template <class ptr_t = void, class smart_t>
    [[nodiscard]] auto out_ptr(smart_t& s) noexcept
    {
        using actual_ptr = conditional_t<is_void_v<ptr_t>, typename smart_t::pointer, ptr_t>;
        return out_ptr_t<smart_t, actual_ptr>(s);
    }

    template <class smart_t, class ptr_t>
    class inout_ptr_t
    {
      public:

        explicit inout_ptr_t(smart_t& s) noexcept
            : smart_(s)
            , raw_(static_cast<ptr_t>(s.release()))
        {
        }

        inout_ptr_t(inout_ptr_t const&) = delete;

        ~inout_ptr_t() noexcept
        {
            if (raw_ != nullptr)
            {
                smart_.reset(static_cast<typename smart_t::element_type*>(raw_));
            }
        }

        [[nodiscard]] operator ptr_t*() noexcept
        {
            return &raw_;
        }

      private:

        smart_t& smart_;
        ptr_t raw_ = nullptr;
    };

    template <class ptr_t = void, class smart_t>
    [[nodiscard]] auto inout_ptr(smart_t& s) noexcept
    {
        using actual_ptr = conditional_t<is_void_v<ptr_t>, typename smart_t::pointer, ptr_t>;
        return inout_ptr_t<smart_t, actual_ptr>(s);
    }

    template <class t, class alloc_t = allocator<t>>
    class indirect
    {
      public:

        using value_type = t;
        using allocator_type = alloc_t;

        constexpr indirect()
            : alloc_()
            , ptr_(alloc_new())
        {
        }

        template <class... args>
            requires (!is_same_v<remove_cvref_t<args>, indirect> && ...)
                && is_constructible_v<t, args...>
        explicit constexpr indirect(args&&... ar)
            : alloc_()
            , ptr_(alloc_new(std::forward<args>(ar)...))
        {
        }

        template <class... args>
        explicit constexpr indirect(in_place_t, args&&... ar)
            : alloc_()
            , ptr_(alloc_new(std::forward<args>(ar)...))
        {
        }

        constexpr indirect(indirect const& other)
            : alloc_(allocator_traits<alloc_t>::select_on_container_copy_construction(other.alloc_))
            , ptr_(other.ptr_ != nullptr ? alloc_new(*other.ptr_) : nullptr)
        {
        }

        constexpr indirect(indirect&& other) noexcept
            : alloc_(std::move(other.alloc_))
            , ptr_(other.ptr_)
        {
            other.ptr_ = nullptr;
        }

        constexpr ~indirect() noexcept
        {
            reset();
        }

        constexpr auto operator=(indirect const& other) -> indirect&
        {
            if (this != &other)
            {
                indirect tmp(other);
                swap(tmp);
            }
            return *this;
        }

        constexpr auto operator=(indirect&& other) noexcept -> indirect&
        {
            if (this != &other)
            {
                reset();
                alloc_ = std::move(other.alloc_);
                ptr_ = other.ptr_;
                other.ptr_ = nullptr;
            }
            return *this;
        }

        [[nodiscard]] constexpr auto valueless_after_move() const noexcept -> bool
        {
            return ptr_ == nullptr;
        }

        [[nodiscard]] constexpr auto get_allocator() const noexcept -> allocator_type
        {
            return alloc_;
        }

        [[nodiscard]] constexpr auto operator*() & noexcept -> t&
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto operator*() const& noexcept -> t const&
        {
            return *ptr_;
        }

        [[nodiscard]] constexpr auto operator*() && noexcept -> t&&
        {
            return std::move(*ptr_);
        }

        [[nodiscard]] constexpr auto operator->() noexcept -> t*
        {
            return ptr_;
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> t const*
        {
            return ptr_;
        }

        constexpr auto swap(indirect& other) noexcept -> void
        {
            std::swap(alloc_, other.alloc_);
            std::swap(ptr_, other.ptr_);
        }

      private:

        template <class... args>
        [[nodiscard]] constexpr auto alloc_new(args&&... ar) -> t*
        {
            t* p = allocator_traits<alloc_t>::allocate(alloc_, 1);
            try
            {
                allocator_traits<alloc_t>::construct(alloc_, p, std::forward<args>(ar)...);
            }
            catch (...)
            {
                allocator_traits<alloc_t>::deallocate(alloc_, p, 1);
                throw;
            }
            return p;
        }

        constexpr auto reset() noexcept -> void
        {
            if (ptr_ != nullptr)
            {
                allocator_traits<alloc_t>::destroy(alloc_, ptr_);
                allocator_traits<alloc_t>::deallocate(alloc_, ptr_, 1);
                ptr_ = nullptr;
            }
        }

        [[no_unique_address]] alloc_t alloc_;
        t* ptr_ = nullptr;
    };

    template <class t, class alloc_t>
    [[nodiscard]] constexpr auto operator==(
        indirect<t, alloc_t> const& a,
        indirect<t, alloc_t> const& b
    ) -> bool
    {
        if (a.valueless_after_move() || b.valueless_after_move())
        {
            return a.valueless_after_move() && b.valueless_after_move();
        }
        return *a == *b;
    }

    template <class t, class alloc_t>
    [[nodiscard]] constexpr auto operator<=>(
        indirect<t, alloc_t> const& a,
        indirect<t, alloc_t> const& b
    )
    {
        if (a.valueless_after_move() || b.valueless_after_move())
        {
            return !a.valueless_after_move() <=> !b.valueless_after_move();
        }
        return *a <=> *b;
    }

    template <class t, class alloc_t>
    constexpr auto swap(indirect<t, alloc_t>& a, indirect<t, alloc_t>& b) noexcept -> void
    {
        a.swap(b);
    }
}

namespace luna::mem_detail
{
    template <class base_t>
    struct poly_ctrl_base
    {
        virtual ~poly_ctrl_base() noexcept = default;
        virtual base_t* ptr() noexcept = 0;
        virtual base_t const* ptr() const noexcept = 0;
        virtual poly_ctrl_base* clone() const = 0;
        virtual void destroy_self() noexcept = 0;
    };

    template <class base_t, class derived_t, class alloc_t>
    struct poly_ctrl final : poly_ctrl_base<base_t>
    {
        [[no_unique_address]] alloc_t alloc;
        derived_t value;

        template <class... args>
        explicit poly_ctrl(alloc_t a, args&&... ar)
            : alloc(std::move(a))
            , value(std::forward<args>(ar)...)
        {
        }

        [[nodiscard]] auto ptr() noexcept -> base_t* override
        {
            return std::addressof(value);
        }

        [[nodiscard]] auto ptr() const noexcept -> base_t const* override
        {
            return std::addressof(value);
        }

        [[nodiscard]] auto clone() const -> poly_ctrl_base<base_t>* override
        {
            using self_alloc_t = typename std::allocator_traits<alloc_t>::template rebind_alloc<poly_ctrl>;
            self_alloc_t sa(alloc);
            poly_ctrl* mem = std::allocator_traits<self_alloc_t>::allocate(sa, 1);
            try
            {
                std::construct_at(mem, alloc, value);
            }
            catch (...)
            {
                std::allocator_traits<self_alloc_t>::deallocate(sa, mem, 1);
                throw;
            }
            return mem;
        }

        auto destroy_self() noexcept -> void override
        {
            using self_alloc_t = typename std::allocator_traits<alloc_t>::template rebind_alloc<poly_ctrl>;
            self_alloc_t sa(alloc);
            this->~poly_ctrl();
            std::allocator_traits<self_alloc_t>::deallocate(sa, this, 1);
        }
    };
}

export namespace std
{
    template <class t, class alloc_t = allocator<t>>
    class polymorphic
    {
      public:

        using value_type = t;
        using allocator_type = alloc_t;

        constexpr polymorphic()
            requires is_default_constructible_v<t>
            : alloc_()
            , cb_(make_ctrl<t>())
        {
        }

        template <class u, class... args>
            requires is_base_of_v<t, u> && is_constructible_v<u, args...>
        explicit constexpr polymorphic(in_place_type_t<u>, args&&... ar)
            : alloc_()
            , cb_(make_ctrl<u>(std::forward<args>(ar)...))
        {
        }

        template <class u>
            requires (!is_same_v<remove_cvref_t<u>, polymorphic>)
                && is_base_of_v<t, remove_cvref_t<u>>
        explicit constexpr polymorphic(u&& val)
            : alloc_()
            , cb_(make_ctrl<remove_cvref_t<u>>(std::forward<u>(val)))
        {
        }

        constexpr polymorphic(polymorphic const& other)
            : alloc_(allocator_traits<alloc_t>::select_on_container_copy_construction(other.alloc_))
            , cb_(other.cb_ != nullptr ? other.cb_->clone() : nullptr)
        {
        }

        constexpr polymorphic(polymorphic&& other) noexcept
            : alloc_(std::move(other.alloc_))
            , cb_(other.cb_)
        {
            other.cb_ = nullptr;
        }

        constexpr ~polymorphic() noexcept
        {
            reset();
        }

        constexpr auto operator=(polymorphic const& other) -> polymorphic&
        {
            if (this != &other)
            {
                polymorphic tmp(other);
                swap(tmp);
            }
            return *this;
        }

        constexpr auto operator=(polymorphic&& other) noexcept -> polymorphic&
        {
            if (this != &other)
            {
                reset();
                alloc_ = std::move(other.alloc_);
                cb_ = other.cb_;
                other.cb_ = nullptr;
            }
            return *this;
        }

        [[nodiscard]] constexpr auto valueless_after_move() const noexcept -> bool
        {
            return cb_ == nullptr;
        }

        [[nodiscard]] constexpr auto get_allocator() const noexcept -> allocator_type
        {
            return alloc_;
        }

        [[nodiscard]] constexpr auto operator*() noexcept -> t&
        {
            return *cb_->ptr();
        }

        [[nodiscard]] constexpr auto operator*() const noexcept -> t const&
        {
            return *cb_->ptr();
        }

        [[nodiscard]] constexpr auto operator->() noexcept -> t*
        {
            return cb_->ptr();
        }

        [[nodiscard]] constexpr auto operator->() const noexcept -> t const*
        {
            return cb_->ptr();
        }

        constexpr auto swap(polymorphic& other) noexcept -> void
        {
            std::swap(alloc_, other.alloc_);
            std::swap(cb_, other.cb_);
        }

      private:

        template <class derived_t, class... args>
        [[nodiscard]] auto make_ctrl(args&&... ar) -> luna::mem_detail::poly_ctrl_base<t>*
        {
            using ctrl_t = luna::mem_detail::poly_ctrl<t, derived_t, alloc_t>;
            using ctrl_alloc_t = typename allocator_traits<alloc_t>::template rebind_alloc<ctrl_t>;
            ctrl_alloc_t ca(alloc_);
            ctrl_t* mem = allocator_traits<ctrl_alloc_t>::allocate(ca, 1);
            try
            {
                std::construct_at(mem, alloc_, std::forward<args>(ar)...);
            }
            catch (...)
            {
                allocator_traits<ctrl_alloc_t>::deallocate(ca, mem, 1);
                throw;
            }
            return mem;
        }

        auto reset() noexcept -> void
        {
            if (cb_ != nullptr)
            {
                cb_->destroy_self();
                cb_ = nullptr;
            }
        }

        [[no_unique_address]] alloc_t alloc_;
        luna::mem_detail::poly_ctrl_base<t>* cb_ = nullptr;
    };

    template <class t, class alloc_t>
    constexpr auto swap(polymorphic<t, alloc_t>& a, polymorphic<t, alloc_t>& b) noexcept -> void
    {
        a.swap(b);
    }
}

export namespace std::pmr
{
    class memory_resource
    {
      public:

        virtual ~memory_resource() = default;

        [[nodiscard]] auto allocate(
            size_t bytes,
            size_t alignment = alignof(max_align_t)
        ) -> void*
        {
            return do_allocate(bytes, alignment);
        }

        auto deallocate(
            void* p,
            size_t bytes,
            size_t alignment = alignof(max_align_t)
        ) -> void
        {
            do_deallocate(p, bytes, alignment);
        }

        [[nodiscard]] auto is_equal(memory_resource const& other) const noexcept -> bool
        {
            return do_is_equal(other);
        }

      protected:

        virtual void* do_allocate(size_t bytes, size_t alignment) = 0;
        virtual void do_deallocate(void* p, size_t bytes, size_t alignment) = 0;
        virtual bool do_is_equal(memory_resource const& other) const noexcept = 0;
    };

    [[nodiscard]] inline auto operator==(
        memory_resource const& a,
        memory_resource const& b
    ) noexcept -> bool
    {
        return &a == &b || a.is_equal(b);
    }
}

namespace luna::pmr_detail
{
    class new_del_res final : public std::pmr::memory_resource
    {
      protected:

        auto do_allocate(std::size_t bytes, std::size_t alignment) -> void* override
        {
            std::size_t al = alignment < 16u ? 16u : alignment;
            std::size_t sz = bytes == 0 ? 1 : bytes;
            void* p = luna::pal::heap_alloc(sz, al);
            if (p == nullptr)
            {
                std::throw_exception(std::bad_alloc());
            }
            return p;
        }

        auto do_deallocate(void* p, std::size_t, std::size_t alignment) -> void override
        {
            if (p != nullptr)
            {
                std::size_t al = alignment < 16u ? 16u : alignment;
                luna::pal::heap_free(p, al);
            }
        }

        auto do_is_equal(std::pmr::memory_resource const& other) const noexcept -> bool override
        {
            return this == &other;
        }
    };

    class null_res final : public std::pmr::memory_resource
    {
      protected:

        auto do_allocate(std::size_t, std::size_t) -> void* override
        {
            std::throw_exception(std::bad_alloc());
        }

        auto do_deallocate(void*, std::size_t, std::size_t) -> void override
        {
        }

        auto do_is_equal(std::pmr::memory_resource const& other) const noexcept -> bool override
        {
            return this == &other;
        }
    };

    inline new_del_res g_new_del_res;
    inline null_res g_null_res;
    inline luna::uptr g_default_res = 0ull;
}

export namespace std::pmr
{
    [[nodiscard]] inline auto new_delete_resource() noexcept -> memory_resource*
    {
        return &luna::pmr_detail::g_new_del_res;
    }

    [[nodiscard]] inline auto null_memory_resource() noexcept -> memory_resource*
    {
        return &luna::pmr_detail::g_null_res;
    }

    [[nodiscard]] inline auto get_default_resource() noexcept -> memory_resource*
    {
        luna::uptr cur = __atomic_load_n(&luna::pmr_detail::g_default_res, __ATOMIC_ACQUIRE);
        if (cur == 0ull)
        {
            return new_delete_resource();
        }
        return reinterpret_cast<memory_resource*>(cur);
    }

    inline auto set_default_resource(memory_resource* r) noexcept -> memory_resource*
    {
        memory_resource* next = r != nullptr ? r : new_delete_resource();
        luna::uptr prev = __atomic_exchange_n(
            &luna::pmr_detail::g_default_res,
            reinterpret_cast<luna::uptr>(next),
            __ATOMIC_ACQ_REL
        );
        if (prev == 0ull)
        {
            return new_delete_resource();
        }
        return reinterpret_cast<memory_resource*>(prev);
    }

    struct pool_options
    {
        size_t max_blocks_per_chunk = 0;
        size_t largest_required_pool_block = 0;
    };

    class monotonic_buffer_resource : public memory_resource
    {
      public:

        monotonic_buffer_resource() noexcept
            : upstream_(get_default_resource())
        {
        }

        explicit monotonic_buffer_resource(memory_resource* upstream) noexcept
            : upstream_(upstream != nullptr ? upstream : get_default_resource())
        {
        }

        explicit monotonic_buffer_resource(size_t initial_size) noexcept
            : upstream_(get_default_resource())
            , next_size_(initial_size > 64 ? initial_size : 64)
        {
        }

        monotonic_buffer_resource(size_t initial_size, memory_resource* upstream) noexcept
            : upstream_(upstream != nullptr ? upstream : get_default_resource())
            , next_size_(initial_size > 64 ? initial_size : 64)
        {
        }

        monotonic_buffer_resource(void* buffer, size_t buffer_size) noexcept
            : upstream_(get_default_resource())
            , initial_buf_(buffer)
            , initial_cap_(buffer_size)
            , cur_ptr_(buffer)
            , cur_space_(buffer_size)
        {
        }

        monotonic_buffer_resource(
            void* buffer,
            size_t buffer_size,
            memory_resource* upstream
        ) noexcept
            : upstream_(upstream != nullptr ? upstream : get_default_resource())
            , initial_buf_(buffer)
            , initial_cap_(buffer_size)
            , cur_ptr_(buffer)
            , cur_space_(buffer_size)
        {
        }

        monotonic_buffer_resource(monotonic_buffer_resource const&) = delete;
        auto operator=(monotonic_buffer_resource const&) -> monotonic_buffer_resource& = delete;

        ~monotonic_buffer_resource()
        {
            release();
        }

        auto release() noexcept -> void
        {
            chunk_node* node = chunks_;
            chunks_ = nullptr;
            while (node != nullptr)
            {
                chunk_node* next = node->next;
                void* base = node->raw_ptr;
                size_t sz = node->raw_bytes;
                size_t al = node->raw_align;
                luna::pal::heap_free(node, alignof(chunk_node));
                upstream_->deallocate(base, sz, al);
                node = next;
            }
            cur_ptr_ = initial_buf_;
            cur_space_ = initial_cap_;
            next_size_ = initial_cap_ > 0 ? initial_cap_ * 2 : 1024;
        }

        [[nodiscard]] auto upstream_resource() const noexcept -> memory_resource*
        {
            return upstream_;
        }

      protected:

        auto do_allocate(size_t bytes, size_t alignment) -> void* override
        {
            size_t al = alignment < 1 ? 1 : alignment;
            size_t req = bytes == 0 ? 1 : bytes;
            if (void* p = std::align(al, req, cur_ptr_, cur_space_))
            {
                cur_ptr_ = static_cast<unsigned char*>(cur_ptr_) + req;
                cur_space_ -= req;
                return p;
            }
            size_t chunk_sz = next_size_;
            if (chunk_sz < req)
            {
                chunk_sz = req;
            }
            size_t chunk_al = al < alignof(max_align_t) ? alignof(max_align_t) : al;
            void* raw = upstream_->allocate(chunk_sz, chunk_al);
            void* node_mem = luna::pal::heap_alloc(sizeof(chunk_node), alignof(chunk_node));
            if (node_mem == nullptr)
            {
                upstream_->deallocate(raw, chunk_sz, chunk_al);
                std::throw_exception(bad_alloc());
            }
            auto* node = static_cast<chunk_node*>(node_mem);
            node->raw_ptr = raw;
            node->raw_bytes = chunk_sz;
            node->raw_align = chunk_al;
            node->next = chunks_;
            chunks_ = node;
            cur_ptr_ = static_cast<unsigned char*>(raw) + req;
            cur_space_ = chunk_sz - req;
            if (next_size_ < chunk_sz * 2)
            {
                next_size_ = chunk_sz * 2;
            }
            return raw;
        }

        auto do_deallocate(void*, size_t, size_t) -> void override
        {
        }

        auto do_is_equal(memory_resource const& other) const noexcept -> bool override
        {
            return this == &other;
        }

      private:

        struct chunk_node
        {
            void* raw_ptr = nullptr;
            size_t raw_bytes = 0;
            size_t raw_align = 0;
            chunk_node* next = nullptr;
        };

        memory_resource* upstream_ = nullptr;
        void* initial_buf_ = nullptr;
        size_t initial_cap_ = 0;
        void* cur_ptr_ = nullptr;
        size_t cur_space_ = 0;
        size_t next_size_ = 1024;
        chunk_node* chunks_ = nullptr;
    };

    class unsynchronized_pool_resource : public memory_resource
    {
      public:

        unsynchronized_pool_resource()
            : unsynchronized_pool_resource(pool_options(), get_default_resource())
        {
        }

        explicit unsynchronized_pool_resource(memory_resource* upstream)
            : unsynchronized_pool_resource(pool_options(), upstream)
        {
        }

        explicit unsynchronized_pool_resource(pool_options const& opts)
            : unsynchronized_pool_resource(opts, get_default_resource())
        {
        }

        unsynchronized_pool_resource(pool_options const& opts, memory_resource* upstream)
            : opts_(opts)
            , upstream_(upstream != nullptr ? upstream : get_default_resource())
        {
            for (size_t i = 0; i < k_pool_bins; ++i)
            {
                free_lists_[i] = nullptr;
            }
        }

        unsynchronized_pool_resource(unsynchronized_pool_resource const&) = delete;
        auto operator=(unsynchronized_pool_resource const&) -> unsynchronized_pool_resource& = delete;

        ~unsynchronized_pool_resource()
        {
            release();
        }

        auto release() noexcept -> void
        {
            for (size_t i = 0; i < k_pool_bins; ++i)
            {
                free_lists_[i] = nullptr;
            }
            alloc_node* cur = allocs_;
            allocs_ = nullptr;
            while (cur != nullptr)
            {
                alloc_node* next = cur->next;
                void* p = cur->raw_ptr;
                size_t sz = cur->raw_bytes;
                size_t al = cur->raw_align;
                luna::pal::heap_free(cur, alignof(alloc_node));
                upstream_->deallocate(p, sz, al);
                cur = next;
            }
        }

        [[nodiscard]] auto upstream_resource() const noexcept -> memory_resource*
        {
            return upstream_;
        }

        [[nodiscard]] auto options() const noexcept -> pool_options
        {
            return opts_;
        }

      protected:

        auto do_allocate(size_t bytes, size_t alignment) -> void* override
        {
            size_t al = alignment < 16u ? 16u : alignment;
            size_t req = bytes == 0 ? 1 : bytes;
            size_t max_pool = opts_.largest_required_pool_block == 0 ? 4096u : opts_.largest_required_pool_block;
            if (req <= max_pool && al <= 64u)
            {
                size_t idx = bin_index(req < al ? al : req);
                if (idx < k_pool_bins)
                {
                    if (free_lists_[idx] != nullptr)
                    {
                        free_node* n = free_lists_[idx];
                        free_lists_[idx] = n->next;
                        return n;
                    }
                    size_t blk_sz = size_t(16) << idx;
                    size_t count = opts_.max_blocks_per_chunk == 0 ? 16u : opts_.max_blocks_per_chunk;
                    if (count > 64u)
                    {
                        count = 64u;
                    }
                    size_t chunk_bytes = blk_sz * count;
                    size_t chunk_al = al < 64u ? 64u : al;
                    void* chunk = upstream_->allocate(chunk_bytes, chunk_al);
                    if (!track_alloc(chunk, chunk_bytes, chunk_al))
                    {
                        upstream_->deallocate(chunk, chunk_bytes, chunk_al);
                        std::throw_exception(bad_alloc());
                    }
                    auto* base = static_cast<unsigned char*>(chunk);
                    for (size_t i = 1; i < count; ++i)
                    {
                        auto* fn = reinterpret_cast<free_node*>(base + i * blk_sz);
                        fn->next = free_lists_[idx];
                        free_lists_[idx] = fn;
                    }
                    return base;
                }
            }
            void* raw = upstream_->allocate(req, al);
            if (!track_alloc(raw, req, al))
            {
                upstream_->deallocate(raw, req, al);
                std::throw_exception(bad_alloc());
            }
            return raw;
        }

        auto do_deallocate(void* p, size_t bytes, size_t alignment) -> void override
        {
            if (p == nullptr)
            {
                return;
            }
            size_t al = alignment < 16u ? 16u : alignment;
            size_t req = bytes == 0 ? 1 : bytes;
            size_t max_pool = opts_.largest_required_pool_block == 0 ? 4096u : opts_.largest_required_pool_block;
            if (req <= max_pool && al <= 64u)
            {
                size_t idx = bin_index(req < al ? al : req);
                if (idx < k_pool_bins)
                {
                    auto* fn = static_cast<free_node*>(p);
                    fn->next = free_lists_[idx];
                    free_lists_[idx] = fn;
                    return;
                }
            }
            alloc_node** link = &allocs_;
            while (*link != nullptr)
            {
                alloc_node* cur = *link;
                if (cur->raw_ptr == p)
                {
                    *link = cur->next;
                    size_t sz = cur->raw_bytes;
                    size_t ral = cur->raw_align;
                    luna::pal::heap_free(cur, alignof(alloc_node));
                    upstream_->deallocate(p, sz, ral);
                    return;
                }
                link = &cur->next;
            }
        }

        auto do_is_equal(memory_resource const& other) const noexcept -> bool override
        {
            return this == &other;
        }

      private:

        static constexpr size_t k_pool_bins = 9;

        struct free_node
        {
            free_node* next = nullptr;
        };

        struct alloc_node
        {
            void* raw_ptr = nullptr;
            size_t raw_bytes = 0;
            size_t raw_align = 0;
            alloc_node* next = nullptr;
        };

        [[nodiscard]] static auto bin_index(size_t bytes) noexcept -> size_t
        {
            size_t sz = 16;
            for (size_t i = 0; i < k_pool_bins; ++i)
            {
                if (bytes <= sz)
                {
                    return i;
                }
                sz <<= 1;
            }
            return k_pool_bins;
        }

        [[nodiscard]] auto track_alloc(void* p, size_t bytes, size_t al) noexcept -> bool
        {
            void* mem = luna::pal::heap_alloc(sizeof(alloc_node), alignof(alloc_node));
            if (mem == nullptr)
            {
                return false;
            }
            auto* node = static_cast<alloc_node*>(mem);
            node->raw_ptr = p;
            node->raw_bytes = bytes;
            node->raw_align = al;
            node->next = allocs_;
            allocs_ = node;
            return true;
        }

        pool_options opts_;
        memory_resource* upstream_ = nullptr;
        free_node* free_lists_[k_pool_bins];
        alloc_node* allocs_ = nullptr;
    };

    class synchronized_pool_resource : public memory_resource
    {
      public:

        synchronized_pool_resource()
            : synchronized_pool_resource(pool_options(), get_default_resource())
        {
        }

        explicit synchronized_pool_resource(memory_resource* upstream)
            : synchronized_pool_resource(pool_options(), upstream)
        {
        }

        explicit synchronized_pool_resource(pool_options const& opts)
            : synchronized_pool_resource(opts, get_default_resource())
        {
        }

        synchronized_pool_resource(pool_options const& opts, memory_resource* upstream)
            : pool_(opts, upstream)
        {
        }

        synchronized_pool_resource(synchronized_pool_resource const&) = delete;
        auto operator=(synchronized_pool_resource const&) -> synchronized_pool_resource& = delete;

        ~synchronized_pool_resource() = default;

        auto release() -> void
        {
            lock();
            pool_.release();
            unlock();
        }

        [[nodiscard]] auto upstream_resource() const noexcept -> memory_resource*
        {
            return pool_.upstream_resource();
        }

        [[nodiscard]] auto options() const noexcept -> pool_options
        {
            return pool_.options();
        }

      protected:

        auto do_allocate(size_t bytes, size_t alignment) -> void* override
        {
            lock();
            void* p = nullptr;
            try
            {
                p = pool_.allocate(bytes, alignment);
            }
            catch (...)
            {
                unlock();
                throw;
            }
            unlock();
            return p;
        }

        auto do_deallocate(void* p, size_t bytes, size_t alignment) -> void override
        {
            lock();
            pool_.deallocate(p, bytes, alignment);
            unlock();
        }

        auto do_is_equal(memory_resource const& other) const noexcept -> bool override
        {
            return this == &other;
        }

      private:

        auto lock() noexcept -> void
        {
            while (__atomic_exchange_n(&lock_word_, 1u, __ATOMIC_ACQUIRE) != 0u)
            {
                (void)luna::pal::futex_wait(&lock_word_, 1u);
            }
        }

        auto unlock() noexcept -> void
        {
            __atomic_store_n(&lock_word_, 0u, __ATOMIC_RELEASE);
            luna::pal::futex_wake_one(&lock_word_);
        }

        unsynchronized_pool_resource pool_;
        unsigned int lock_word_ = 0u;
    };

    template <class t = byte>
    class polymorphic_allocator
    {
      public:

        using value_type = t;

        polymorphic_allocator() noexcept
            : mr_(get_default_resource())
        {
        }

        polymorphic_allocator(memory_resource* r) noexcept
            : mr_(r != nullptr ? r : get_default_resource())
        {
        }

        polymorphic_allocator(polymorphic_allocator const&) = default;

        template <class u>
        polymorphic_allocator(polymorphic_allocator<u> const& other) noexcept
            : mr_(other.resource())
        {
        }

        auto operator=(polymorphic_allocator const&) -> polymorphic_allocator& = delete;

        [[nodiscard]] auto allocate(size_t n) -> t*
        {
            if (n > (~size_t(0)) / sizeof(t))
            {
                std::throw_exception(bad_array_new_length());
            }
            return static_cast<t*>(mr_->allocate(n * sizeof(t), alignof(t)));
        }

        auto deallocate(t* p, size_t n) noexcept -> void
        {
            mr_->deallocate(p, n * sizeof(t), alignof(t));
        }

        [[nodiscard]] auto allocate_bytes(
            size_t nbytes,
            size_t alignment = alignof(max_align_t)
        ) -> void*
        {
            return mr_->allocate(nbytes, alignment);
        }

        auto deallocate_bytes(
            void* p,
            size_t nbytes,
            size_t alignment = alignof(max_align_t)
        ) noexcept -> void
        {
            mr_->deallocate(p, nbytes, alignment);
        }

        template <class u>
        [[nodiscard]] auto allocate_object(size_t n = 1) -> u*
        {
            if (n > (~size_t(0)) / sizeof(u))
            {
                std::throw_exception(bad_array_new_length());
            }
            return static_cast<u*>(allocate_bytes(n * sizeof(u), alignof(u)));
        }

        template <class u>
        auto deallocate_object(u* p, size_t n = 1) noexcept -> void
        {
            deallocate_bytes(p, n * sizeof(u), alignof(u));
        }

        template <class u, class... args>
        [[nodiscard]] auto new_object(args&&... ar) -> u*
        {
            u* p = allocate_object<u>(1);
            try
            {
                construct(p, std::forward<args>(ar)...);
            }
            catch (...)
            {
                deallocate_object(p, 1);
                throw;
            }
            return p;
        }

        template <class u>
        auto delete_object(u* p) noexcept -> void
        {
            if (p != nullptr)
            {
                destroy(p);
                deallocate_object(p, 1);
            }
        }

        template <class u, class... args>
        auto construct(u* p, args&&... ar) -> void
        {
            std::uninitialized_construct_using_allocator(p, *this, std::forward<args>(ar)...);
        }

        template <class u>
        auto destroy(u* p) noexcept -> void
        {
            std::destroy_at(p);
        }

        // lint:ignore-next-line style.id-length reason="ISO C++ standard identifier"
        [[nodiscard]] auto select_on_container_copy_construction() const noexcept -> polymorphic_allocator
        {
            return polymorphic_allocator();
        }

        [[nodiscard]] auto resource() const noexcept -> memory_resource*
        {
            return mr_;
        }

      private:

        memory_resource* mr_ = nullptr;
    };

    template <class t1, class t2>
    [[nodiscard]] inline auto operator==(
        polymorphic_allocator<t1> const& a,
        polymorphic_allocator<t2> const& b
    ) noexcept -> bool
    {
        return *a.resource() == *b.resource();
    }
}

export namespace luna
{
    using std::addressof;
    using std::align;
    using std::allocate_shared;
    using std::allocation_result;
    using std::allocator;
    using std::allocator_arg;
    using std::allocator_arg_t;
    using std::allocator_traits;
    using std::assume_aligned;
    using std::const_pointer_cast;
    using std::construct_at;
    using std::default_delete;
    using std::destroy;
    using std::destroy_at;
    using std::destroy_n;
    using std::dynamic_pointer_cast;
    using std::enable_shared_from_this;
    using std::indirect;
    using std::inout_ptr;
    using std::make_obj_using_allocator;
    using std::make_shared;
    using std::make_unique;
    using std::out_ptr;
    using std::owner_equal;
    using std::owner_hash;
    using std::owner_less;
    using std::pointer_traits;
    using std::polymorphic;
    using std::reinterpret_pointer_cast;
    using std::scoped_allocator_adaptor;
    using std::shared_ptr;
    using std::start_lifetime_as;
    using std::start_lifetime_as_array;
    using std::static_pointer_cast;
    using std::to_address;
    using std::uninitialized_copy;
    using std::uninitialized_copy_n;
    using std::uninitialized_default_construct;
    using std::uninitialized_default_construct_n;
    using std::uninitialized_fill;
    using std::uninitialized_fill_n;
    using std::uninitialized_move;
    using std::uninitialized_move_n;
    using std::uninitialized_value_construct;
    using std::uninitialized_value_construct_n;
    using std::unique_ptr;
    using std::uses_allocator;
    using std::uses_allocator_v;
    using std::weak_ptr;
}

static_assert(sizeof(std::unique_ptr<int>) == 8 && alignof(std::unique_ptr<int>) == 8);
static_assert(sizeof(std::shared_ptr<int>) == 16 && alignof(std::shared_ptr<int>) == 8);
