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
import std.collections.sequence;

namespace luna::assoc_detail
{
    template <class compare, class = void>
    struct is_transparent_comp : std::false_type
    {
    };

    template <class compare>
    struct is_transparent_comp<compare, std::void_t<typename compare::is_transparent>> : std::true_type
    {
    };

    template <class compare>
    inline constexpr bool is_transparent_v = is_transparent_comp<compare>::value;

    template <class hash_t, class eq_t>
    inline constexpr bool is_transparent_hash_v =
        is_transparent_v<hash_t> && is_transparent_v<eq_t>;

    template <class alloc_t>
    struct node_alloc_guard
    {
        using traits = std::allocator_traits<alloc_t>;
        using ptr_t = typename traits::pointer;

        alloc_t& alloc;
        ptr_t ptr = nullptr;

        constexpr node_alloc_guard(alloc_t& a, ptr_t p) noexcept
            : alloc(a)
            , ptr(p)
        {
        }

        constexpr ~node_alloc_guard()
        {
            if (ptr != nullptr)
            {
                traits::deallocate(alloc, ptr, 1u);
            }
        }

        constexpr ptr_t release() noexcept
        {
            ptr_t out = ptr;
            ptr = nullptr;
            return out;
        }
    };

    template <class it1, class it2>
    [[nodiscard]] constexpr bool assoc_equal(
        it1 first1,
        it1 last1,
        it2 first2,
        it2 last2
    )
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
    [[nodiscard]] constexpr auto assoc_cmp_3way(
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

    // -------------------------------------------------------------------------
    // Red-Black Tree primitives
    // -------------------------------------------------------------------------

    struct rb_node_base
    {
        bool is_red = false;
        rb_node_base* parent = nullptr;
        rb_node_base* left = nullptr;
        rb_node_base* right = nullptr;
    };

    [[nodiscard]] constexpr rb_node_base* rb_min(rb_node_base* x) noexcept
    {
        while (x->left != nullptr)
        {
            x = x->left;
        }
        return x;
    }

    [[nodiscard]] constexpr rb_node_base* rb_max(rb_node_base* x) noexcept
    {
        while (x->right != nullptr)
        {
            x = x->right;
        }
        return x;
    }

    [[nodiscard]] constexpr rb_node_base* rb_next(rb_node_base* x) noexcept
    {
        if (x->right != nullptr)
        {
            return rb_min(x->right);
        }
        rb_node_base* y = x->parent;
        while (x == y->right)
        {
            x = y;
            y = y->parent;
        }
        if (x->right != y)
        {
            x = y;
        }
        return x;
    }

    [[nodiscard]] constexpr rb_node_base* rb_prev(rb_node_base* x) noexcept
    {
        if (x->is_red && x->parent->parent == x)
        {
            return x->right;
        }
        if (x->left != nullptr)
        {
            return rb_max(x->left);
        }
        rb_node_base* y = x->parent;
        while (x == y->left)
        {
            x = y;
            y = y->parent;
        }
        return y;
    }

    constexpr void rb_rotate_left(rb_node_base* x, rb_node_base*& root) noexcept
    {
        rb_node_base* y = x->right;
        x->right = y->left;
        if (y->left != nullptr)
        {
            y->left->parent = x;
        }
        y->parent = x->parent;
        if (x == root)
        {
            root = y;
        }
        else if (x == x->parent->left)
        {
            x->parent->left = y;
        }
        else
        {
            x->parent->right = y;
        }
        y->left = x;
        x->parent = y;
    }

    constexpr void rb_rotate_right(rb_node_base* x, rb_node_base*& root) noexcept
    {
        rb_node_base* y = x->left;
        x->left = y->right;
        if (y->right != nullptr)
        {
            y->right->parent = x;
        }
        y->parent = x->parent;
        if (x == root)
        {
            root = y;
        }
        else if (x == x->parent->right)
        {
            x->parent->right = y;
        }
        else
        {
            x->parent->left = y;
        }
        y->right = x;
        x->parent = y;
    }

    constexpr void rb_insert_and_rebalance(
        bool insert_left,
        rb_node_base* x,
        rb_node_base* p,
        rb_node_base& header
    ) noexcept
    {
        rb_node_base*& root = header.parent;
        x->parent = p;
        x->left = nullptr;
        x->right = nullptr;
        x->is_red = true;
        if (insert_left)
        {
            p->left = x;
            if (p == std::addressof(header))
            {
                header.parent = x;
                header.right = x;
            }
            else if (p == header.left)
            {
                header.left = x;
            }
        }
        else
        {
            p->right = x;
            if (p == header.right)
            {
                header.right = x;
            }
        }
        while (x != root && x->parent->is_red)
        {
            rb_node_base* gp = x->parent->parent;
            if (x->parent == gp->left)
            {
                rb_node_base* u = gp->right;
                if (u != nullptr && u->is_red)
                {
                    x->parent->is_red = false;
                    u->is_red = false;
                    gp->is_red = true;
                    x = gp;
                }
                else
                {
                    if (x == x->parent->right)
                    {
                        x = x->parent;
                        rb_rotate_left(x, root);
                    }
                    x->parent->is_red = false;
                    gp->is_red = true;
                    rb_rotate_right(gp, root);
                }
            }
            else
            {
                rb_node_base* u = gp->left;
                if (u != nullptr && u->is_red)
                {
                    x->parent->is_red = false;
                    u->is_red = false;
                    gp->is_red = true;
                    x = gp;
                }
                else
                {
                    if (x == x->parent->left)
                    {
                        x = x->parent;
                        rb_rotate_right(x, root);
                    }
                    x->parent->is_red = false;
                    gp->is_red = true;
                    rb_rotate_left(gp, root);
                }
            }
        }
        root->is_red = false;
    }

    constexpr rb_node_base* rb_erase_rebalance(rb_node_base* z, rb_node_base& header) noexcept
    {
        rb_node_base*& root = header.parent;
        rb_node_base*& leftmost = header.left;
        rb_node_base*& rightmost = header.right;
        rb_node_base* y = z;
        rb_node_base* x = nullptr;
        rb_node_base* x_parent = nullptr;

        if (y->left == nullptr)
        {
            x = y->right;
        }
        else if (y->right == nullptr)
        {
            x = y->left;
        }
        else
        {
            y = y->right;
            while (y->left != nullptr)
            {
                y = y->left;
            }
            x = y->right;
        }

        if (y != z)
        {
            z->left->parent = y;
            y->left = z->left;
            if (y != z->right)
            {
                x_parent = y->parent;
                if (x != nullptr)
                {
                    x->parent = y->parent;
                }
                y->parent->left = x;
                y->right = z->right;
                z->right->parent = y;
            }
            else
            {
                x_parent = y;
            }
            if (root == z)
            {
                root = y;
            }
            else if (z->parent->left == z)
            {
                z->parent->left = y;
            }
            else
            {
                z->parent->right = y;
            }
            y->parent = z->parent;
            bool tmp_red = y->is_red;
            y->is_red = z->is_red;
            z->is_red = tmp_red;
            y = z;
        }
        else
        {
            x_parent = y->parent;
            if (x != nullptr)
            {
                x->parent = y->parent;
            }
            if (root == z)
            {
                root = x;
            }
            else if (z->parent->left == z)
            {
                z->parent->left = x;
            }
            else
            {
                z->parent->right = x;
            }
            if (leftmost == z)
            {
                leftmost = z->right == nullptr ? z->parent : rb_min(x);
            }
            if (rightmost == z)
            {
                rightmost = z->left == nullptr ? z->parent : rb_max(x);
            }
        }

        if (!y->is_red)
        {
            while (x != root && (x == nullptr || !x->is_red))
            {
                if (x == x_parent->left)
                {
                    rb_node_base* w = x_parent->right;
                    if (w->is_red)
                    {
                        w->is_red = false;
                        x_parent->is_red = true;
                        rb_rotate_left(x_parent, root);
                        w = x_parent->right;
                    }
                    if ((w->left == nullptr || !w->left->is_red)
                        && (w->right == nullptr || !w->right->is_red))
                    {
                        w->is_red = true;
                        x = x_parent;
                        x_parent = x_parent->parent;
                    }
                    else
                    {
                        if (w->right == nullptr || !w->right->is_red)
                        {
                            if (w->left != nullptr)
                            {
                                w->left->is_red = false;
                            }
                            w->is_red = true;
                            rb_rotate_right(w, root);
                            w = x_parent->right;
                        }
                        w->is_red = x_parent->is_red;
                        x_parent->is_red = false;
                        if (w->right != nullptr)
                        {
                            w->right->is_red = false;
                        }
                        rb_rotate_left(x_parent, root);
                        break;
                    }
                }
                else
                {
                    rb_node_base* w = x_parent->left;
                    if (w->is_red)
                    {
                        w->is_red = false;
                        x_parent->is_red = true;
                        rb_rotate_right(x_parent, root);
                        w = x_parent->left;
                    }
                    if ((w->right == nullptr || !w->right->is_red)
                        && (w->left == nullptr || !w->left->is_red))
                    {
                        w->is_red = true;
                        x = x_parent;
                        x_parent = x_parent->parent;
                    }
                    else
                    {
                        if (w->left == nullptr || !w->left->is_red)
                        {
                            if (w->right != nullptr)
                            {
                                w->right->is_red = false;
                            }
                            w->is_red = true;
                            rb_rotate_left(w, root);
                            w = x_parent->left;
                        }
                        w->is_red = x_parent->is_red;
                        x_parent->is_red = false;
                        if (w->left != nullptr)
                        {
                            w->left->is_red = false;
                        }
                        rb_rotate_right(x_parent, root);
                        break;
                    }
                }
            }
            if (x != nullptr)
            {
                x->is_red = false;
            }
        }
        return y;
    }

    template <class value_t>
    struct rb_node : rb_node_base
    {
        union storage_u
        {
            unsigned char uninit;
            value_t val;

            constexpr storage_u() noexcept
                : uninit(0u)
            {
            }

            constexpr ~storage_u()
            {
            }
        };

        storage_u data;

        constexpr rb_node() noexcept = default;
    };

    template <class key_t, class val_t, class key_of_val, class comp_t, class alloc_t, bool multi>
    class rb_tree;

    template <class node_t, class alloc_t, bool is_map>
    class tree_node_handle
    {
        template <class k, class v, class kov, class c, class a, bool m>
        friend class rb_tree;

        using node_alloc = typename std::allocator_traits<alloc_t>::template rebind_alloc<node_t>;
        using node_traits = std::allocator_traits<node_alloc>;

        node_t* ptr_ = nullptr;
        [[no_unique_address]] std::optional<node_alloc> alloc_;

        constexpr void destroy_if_owned() noexcept
        {
            if (ptr_ != nullptr)
            {
                node_traits::destroy(*alloc_, std::addressof(ptr_->data.val));
                std::destroy_at(ptr_);
                node_traits::deallocate(*alloc_, ptr_, 1u);
                ptr_ = nullptr;
                alloc_.reset();
            }
        }

        constexpr tree_node_handle(node_t* p, const node_alloc& a)
            : ptr_(p)
            , alloc_(a)
        {
        }

    public:
        using allocator_type = alloc_t;

        constexpr tree_node_handle() noexcept = default;

        constexpr tree_node_handle(tree_node_handle&& other) noexcept
            : ptr_(other.ptr_)
            , alloc_(std::move(other.alloc_))
        {
            other.ptr_ = nullptr;
            other.alloc_.reset();
        }

        constexpr tree_node_handle& operator=(tree_node_handle&& other) noexcept
        {
            if (this != &other)
            {
                destroy_if_owned();
                ptr_ = other.ptr_;
                alloc_ = std::move(other.alloc_);
                other.ptr_ = nullptr;
                other.alloc_.reset();
            }
            return *this;
        }

        tree_node_handle(const tree_node_handle&) = delete;
        tree_node_handle& operator=(const tree_node_handle&) = delete;

        constexpr ~tree_node_handle()
        {
            destroy_if_owned();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return ptr_ == nullptr;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const
        {
            return allocator_type(*alloc_);
        }

        constexpr void swap(tree_node_handle& other) noexcept
        {
            std::swap(ptr_, other.ptr_);
            std::swap(alloc_, other.alloc_);
        }
    };

    template <class key_t, class mapped_t, class node_t, class alloc_t>
    class map_node_handle : public tree_node_handle<node_t, alloc_t, true>
    {
        using base = tree_node_handle<node_t, alloc_t, true>;

        template <class k, class v, class kov, class c, class a, bool m>
        friend class rb_tree;

        using base::base;

    public:
        using key_type = key_t;
        using mapped_type = mapped_t;

        constexpr map_node_handle() noexcept = default;
        constexpr map_node_handle(map_node_handle&&) noexcept = default;
        constexpr map_node_handle& operator=(map_node_handle&&) noexcept = default;

        [[nodiscard]] constexpr key_type& key() const noexcept
        {
            return const_cast<key_type&>(this->ptr_->data.val.first);
        }

        [[nodiscard]] constexpr mapped_type& mapped() const noexcept
        {
            return this->ptr_->data.val.second;
        }
    };

    template <class value_t, class node_t, class alloc_t>
    class set_node_handle : public tree_node_handle<node_t, alloc_t, false>
    {
        using base = tree_node_handle<node_t, alloc_t, false>;

        template <class k, class v, class kov, class c, class a, bool m>
        friend class rb_tree;

        using base::base;

    public:
        using value_type = value_t;

        constexpr set_node_handle() noexcept = default;
        constexpr set_node_handle(set_node_handle&&) noexcept = default;
        constexpr set_node_handle& operator=(set_node_handle&&) noexcept = default;

        [[nodiscard]] constexpr value_type& value() const noexcept
        {
            return const_cast<value_type&>(this->ptr_->data.val);
        }
    };

    template <class key_t, class val_t, class key_of_val, class comp_t, class alloc_t, bool multi>
    class rb_tree
    {
    public:
        using node_t = rb_node<val_t>;
        using node_alloc = typename std::allocator_traits<alloc_t>::template rebind_alloc<node_t>;
        using node_traits = std::allocator_traits<node_alloc>;
        using alloc_traits = std::allocator_traits<alloc_t>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;

        class const_iterator;

        class iterator
        {
            friend class rb_tree;
            friend class const_iterator;

            rb_node_base* cur_ = nullptr;

            constexpr explicit iterator(rb_node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = std::bidirectional_iterator_tag;
            using value_type = val_t;
            using difference_type = rb_tree::difference_type;
            using pointer = val_t*;
            using reference = val_t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<node_t*>(cur_)->data.val);
            }

            constexpr iterator& operator++() noexcept
            {
                cur_ = rb_next(cur_);
                return *this;
            }

            constexpr iterator operator++(int) noexcept
            {
                iterator tmp(*this);
                cur_ = rb_next(cur_);
                return tmp;
            }

            constexpr iterator& operator--() noexcept
            {
                cur_ = rb_prev(cur_);
                return *this;
            }

            constexpr iterator operator--(int) noexcept
            {
                iterator tmp(*this);
                cur_ = rb_prev(cur_);
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        class const_iterator
        {
            friend class rb_tree;

            const rb_node_base* cur_ = nullptr;

            constexpr explicit const_iterator(const rb_node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = std::bidirectional_iterator_tag;
            using value_type = val_t;
            using difference_type = rb_tree::difference_type;
            using pointer = const val_t*;
            using reference = const val_t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : cur_(it.cur_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<const node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<const node_t*>(cur_)->data.val);
            }

            constexpr const_iterator& operator++() noexcept
            {
                cur_ = rb_next(const_cast<rb_node_base*>(cur_));
                return *this;
            }

            constexpr const_iterator operator++(int) noexcept
            {
                const_iterator tmp(*this);
                cur_ = rb_next(const_cast<rb_node_base*>(cur_));
                return tmp;
            }

            constexpr const_iterator& operator--() noexcept
            {
                cur_ = rb_prev(const_cast<rb_node_base*>(cur_));
                return *this;
            }

            constexpr const_iterator operator--(int) noexcept
            {
                const_iterator tmp(*this);
                cur_ = rb_prev(const_cast<rb_node_base*>(cur_));
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const const_iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        rb_node_base header_;
        size_type size_ = 0u;
        [[no_unique_address]] comp_t comp_;
        [[no_unique_address]] node_alloc alloc_;

        constexpr void init_header() noexcept
        {
            header_.is_red = true;
            header_.parent = nullptr;
            header_.left = std::addressof(header_);
            header_.right = std::addressof(header_);
            size_ = 0u;
        }

        template <class... args>
        constexpr node_t* create_node(args&&... a)
        {
            node_t* n = node_traits::allocate(alloc_, 1u);
            node_alloc_guard<node_alloc> guard(alloc_, n);
            std::construct_at(n);
            node_traits::construct(alloc_, std::addressof(n->data.val), std::forward<args>(a)...);
            guard.release();
            return n;
        }

        constexpr void destroy_node(node_t* n) noexcept
        {
            node_traits::destroy(alloc_, std::addressof(n->data.val));
            std::destroy_at(n);
            node_traits::deallocate(alloc_, n, 1u);
        }

        constexpr void erase_subtree(rb_node_base* x) noexcept
        {
            while (x != nullptr)
            {
                erase_subtree(x->right);
                rb_node_base* l = x->left;
                destroy_node(static_cast<node_t*>(x));
                x = l;
            }
        }

        constexpr rb_node_base* clone_subtree(const rb_node_base* x, rb_node_base* p)
        {
            node_t* top = create_node(static_cast<const node_t*>(x)->data.val);
            top->is_red = x->is_red;
            top->parent = p;
            try
            {
                if (x->right != nullptr)
                {
                    top->right = clone_subtree(x->right, top);
                }
                rb_node_base* cur_src = x->left;
                rb_node_base* cur_dst = top;
                while (cur_src != nullptr)
                {
                    node_t* left_node = create_node(static_cast<const node_t*>(cur_src)->data.val);
                    left_node->is_red = cur_src->is_red;
                    left_node->parent = cur_dst;
                    cur_dst->left = left_node;
                    if (cur_src->right != nullptr)
                    {
                        left_node->right = clone_subtree(cur_src->right, left_node);
                    }
                    cur_src = cur_src->left;
                    cur_dst = left_node;
                }
            }
            catch (...)
            {
                erase_subtree(top);
                throw;
            }
            return top;
        }

        constexpr void copy_tree_from(const rb_tree& other)
        {
            if (other.header_.parent == nullptr)
            {
                init_header();
                return;
            }
            header_.parent = clone_subtree(other.header_.parent, std::addressof(header_));
            header_.left = rb_min(header_.parent);
            header_.right = rb_max(header_.parent);
            size_ = other.size_;
        }

        constexpr void steal_from(rb_tree& other) noexcept
        {
            if (other.header_.parent == nullptr)
            {
                init_header();
                return;
            }
            header_.parent = other.header_.parent;
            header_.left = other.header_.left;
            header_.right = other.header_.right;
            header_.parent->parent = std::addressof(header_);
            size_ = other.size_;
            other.init_header();
        }

        constexpr rb_tree() noexcept(noexcept(comp_t()) && noexcept(alloc_t()))
            : comp_()
            , alloc_()
        {
            init_header();
        }

        constexpr rb_tree(const comp_t& c, const alloc_t& a)
            : comp_(c)
            , alloc_(a)
        {
            init_header();
        }

        constexpr rb_tree(const rb_tree& other)
            : comp_(other.comp_)
            , alloc_(node_traits::select_on_container_copy_construction(other.alloc_))
        {
            init_header();
            copy_tree_from(other);
        }

        constexpr rb_tree(const rb_tree& other, const alloc_t& a)
            : comp_(other.comp_)
            , alloc_(a)
        {
            init_header();
            copy_tree_from(other);
        }

        constexpr rb_tree(rb_tree&& other) noexcept
            : comp_(std::move(other.comp_))
            , alloc_(std::move(other.alloc_))
        {
            steal_from(other);
        }

        constexpr ~rb_tree()
        {
            clear();
        }

        constexpr void clear() noexcept
        {
            erase_subtree(header_.parent);
            init_header();
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(header_.left);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(header_.left);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(std::addressof(header_));
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(std::addressof(header_));
        }

        template <class k>
        [[nodiscard]] constexpr const key_t& key_of(const rb_node_base* p) const noexcept
        {
            return key_of_val()(static_cast<const node_t*>(p)->data.val);
        }

        template <class k>
        [[nodiscard]] constexpr rb_node_base* lower_bound_node(const k& key) const noexcept
        {
            rb_node_base* x = header_.parent;
            rb_node_base* y = const_cast<rb_node_base*>(std::addressof(header_));
            while (x != nullptr)
            {
                if (!comp_(key_of_val()(static_cast<const node_t*>(x)->data.val), key))
                {
                    y = x;
                    x = x->left;
                }
                else
                {
                    x = x->right;
                }
            }
            return y;
        }

        template <class k>
        [[nodiscard]] constexpr rb_node_base* upper_bound_node(const k& key) const noexcept
        {
            rb_node_base* x = header_.parent;
            rb_node_base* y = const_cast<rb_node_base*>(std::addressof(header_));
            while (x != nullptr)
            {
                if (comp_(key, key_of_val()(static_cast<const node_t*>(x)->data.val)))
                {
                    y = x;
                    x = x->left;
                }
                else
                {
                    x = x->right;
                }
            }
            return y;
        }

        template <class k>
        [[nodiscard]] constexpr rb_node_base* find_node(const k& key) const noexcept
        {
            rb_node_base* lb = lower_bound_node(key);
            if (lb != std::addressof(header_)
                && !comp_(key, key_of_val()(static_cast<const node_t*>(lb)->data.val)))
            {
                return lb;
            }
            return const_cast<rb_node_base*>(std::addressof(header_));
        }

        template <class k>
        [[nodiscard]] constexpr std::pair<rb_node_base*, bool> find_insert_pos_unique(
            const k& key
        ) const noexcept
        {
            rb_node_base* y = const_cast<rb_node_base*>(std::addressof(header_));
            rb_node_base* x = header_.parent;
            bool go_left = true;
            while (x != nullptr)
            {
                y = x;
                go_left = comp_(key, key_of_val()(static_cast<const node_t*>(x)->data.val));
                x = go_left ? x->left : x->right;
            }
            rb_node_base* j = y;
            if (go_left)
            {
                if (j == header_.left)
                {
                    return std::pair<rb_node_base*, bool>(y, true);
                }
                j = rb_prev(j);
            }
            if (comp_(key_of_val()(static_cast<const node_t*>(j)->data.val), key))
            {
                return std::pair<rb_node_base*, bool>(y, go_left);
            }
            return std::pair<rb_node_base*, bool>(j, false);
        }

        constexpr std::pair<iterator, bool> insert_unique_node(node_t* n)
        {
            const key_t& k = key_of_val()(n->data.val);
            rb_node_base* y = std::addressof(header_);
            rb_node_base* x = header_.parent;
            bool go_left = true;
            while (x != nullptr)
            {
                y = x;
                go_left = comp_(k, key_of_val()(static_cast<const node_t*>(x)->data.val));
                x = go_left ? x->left : x->right;
            }
            rb_node_base* j = y;
            if (go_left)
            {
                if (j == header_.left)
                {
                    rb_insert_and_rebalance(true, n, y, header_);
                    ++size_;
                    return std::pair<iterator, bool>(iterator(n), true);
                }
                j = rb_prev(j);
            }
            if (comp_(key_of_val()(static_cast<const node_t*>(j)->data.val), k))
            {
                rb_insert_and_rebalance(go_left, n, y, header_);
                ++size_;
                return std::pair<iterator, bool>(iterator(n), true);
            }
            return std::pair<iterator, bool>(iterator(j), false);
        }

        constexpr iterator insert_equal_node(node_t* n)
        {
            const key_t& k = key_of_val()(n->data.val);
            rb_node_base* y = std::addressof(header_);
            rb_node_base* x = header_.parent;
            bool go_left = true;
            while (x != nullptr)
            {
                y = x;
                go_left = comp_(k, key_of_val()(static_cast<const node_t*>(x)->data.val));
                x = go_left ? x->left : x->right;
            }
            rb_insert_and_rebalance(go_left, n, y, header_);
            ++size_;
            return iterator(n);
        }

        template <class... args>
        constexpr std::pair<iterator, bool> emplace_unique(args&&... a)
        {
            node_t* n = create_node(std::forward<args>(a)...);
            auto res = insert_unique_node(n);
            if (!res.second)
            {
                destroy_node(n);
            }
            return res;
        }

        template <class... args>
        constexpr iterator emplace_equal(args&&... a)
        {
            node_t* n = create_node(std::forward<args>(a)...);
            return insert_equal_node(n);
        }

        constexpr iterator erase_pos(const_iterator pos) noexcept
        {
            rb_node_base* p = const_cast<rb_node_base*>(pos.cur_);
            rb_node_base* nxt = rb_next(p);
            rb_node_base* erased = rb_erase_rebalance(p, header_);
            --size_;
            destroy_node(static_cast<node_t*>(erased));
            return iterator(nxt);
        }

        constexpr node_t* extract_pos(const_iterator pos) noexcept
        {
            rb_node_base* p = const_cast<rb_node_base*>(pos.cur_);
            rb_node_base* erased = rb_erase_rebalance(p, header_);
            --size_;
            return static_cast<node_t*>(erased);
        }

        constexpr void copy_assign(const rb_tree& other)
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_copy_assignment::value)
            {
                if (alloc_ != other.alloc_)
                {
                    clear();
                    alloc_ = other.alloc_;
                    comp_ = other.comp_;
                    copy_tree_from(other);
                    return;
                }
            }
            rb_tree tmp(other, alloc_);
            clear();
            comp_ = other.comp_;
            steal_from(tmp);
        }

        constexpr void move_assign(rb_tree& other)
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_move_assignment::value)
            {
                clear();
                alloc_ = std::move(other.alloc_);
                comp_ = std::move(other.comp_);
                steal_from(other);
            }
            else if (alloc_ == other.alloc_)
            {
                clear();
                comp_ = std::move(other.comp_);
                steal_from(other);
            }
            else
            {
                rb_tree tmp(alloc_);
                tmp.comp_ = other.comp_;
                for (auto it = other.begin(); it != other.end(); ++it)
                {
                    node_t* n = tmp.create_node(std::move(*it));
                    if constexpr (multi)
                    {
                        tmp.insert_equal_node(n);
                    }
                    else
                    {
                        tmp.insert_unique_node(n);
                    }
                }
                clear();
                comp_ = tmp.comp_;
                steal_from(tmp);
            }
        }

        constexpr void swap_tree(rb_tree& other) noexcept
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(comp_, other.comp_);
            rb_tree tmp;
            tmp.steal_from(*this);
            steal_from(other);
            other.steal_from(tmp);
        }
    };

    template <class key_t, class val_t>
    struct map_key_of
    {
        [[nodiscard]] constexpr const key_t& operator()(const val_t& v) const noexcept
        {
            return v.first;
        }
    };

    template <class key_t>
    struct set_key_of
    {
        [[nodiscard]] constexpr const key_t& operator()(const key_t& k) const noexcept
        {
            return k;
        }
    };

    // -------------------------------------------------------------------------
    // Bucketed Hash Table primitives (pointer-stable across rehash)
    // -------------------------------------------------------------------------

    struct hash_node_base
    {
        hash_node_base* next = nullptr;
        std::size_t hash_code = 0u;
    };

    template <class val_t>
    struct hash_node : hash_node_base
    {
        union storage_u
        {
            unsigned char uninit;
            val_t val;

            constexpr storage_u() noexcept
                : uninit(0u)
            {
            }

            constexpr ~storage_u()
            {
            }
        };

        storage_u data;

        constexpr hash_node() noexcept = default;
    };

    template <
        class key_t,
        class val_t,
        class key_of_val,
        class hash_t,
        class eq_t,
        class alloc_t,
        bool multi>
    class hash_table
    {
    public:
        using node_t = hash_node<val_t>;
        using node_alloc = typename std::allocator_traits<alloc_t>::template rebind_alloc<node_t>;
        using node_traits = std::allocator_traits<node_alloc>;
        using bkt_alloc =
            typename std::allocator_traits<alloc_t>::template rebind_alloc<hash_node_base*>;
        using bkt_traits = std::allocator_traits<bkt_alloc>;
        using alloc_traits = std::allocator_traits<alloc_t>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;

        class const_iterator;

        class iterator
        {
            friend class hash_table;
            friend class const_iterator;

            hash_node_base* cur_ = nullptr;

            constexpr explicit iterator(hash_node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = val_t;
            using difference_type = hash_table::difference_type;
            using pointer = val_t*;
            using reference = val_t&;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<node_t*>(cur_)->data.val);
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
            friend class hash_table;

            const hash_node_base* cur_ = nullptr;

            constexpr explicit const_iterator(const hash_node_base* p) noexcept
                : cur_(p)
            {
            }

        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = val_t;
            using difference_type = hash_table::difference_type;
            using pointer = const val_t*;
            using reference = const val_t&;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : cur_(it.cur_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<const node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<const node_t*>(cur_)->data.val);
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

        class const_local_iterator;

        class local_iterator
        {
            friend class hash_table;
            friend class const_local_iterator;

            hash_node_base* cur_ = nullptr;
            size_type bkt_ = 0u;
            size_type bkt_cnt_ = 0u;

            constexpr local_iterator(hash_node_base* p, size_type b, size_type bc) noexcept
                : cur_(p)
                , bkt_(b)
                , bkt_cnt_(bc)
            {
            }

        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = val_t;
            using difference_type = hash_table::difference_type;
            using pointer = val_t*;
            using reference = val_t&;

            constexpr local_iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<node_t*>(cur_)->data.val);
            }

            constexpr local_iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                if (cur_ != nullptr && (cur_->hash_code % bkt_cnt_) != bkt_)
                {
                    cur_ = nullptr;
                }
                return *this;
            }

            constexpr local_iterator operator++(int) noexcept
            {
                local_iterator tmp(*this);
                ++(*this);
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const local_iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        class const_local_iterator
        {
            friend class hash_table;

            const hash_node_base* cur_ = nullptr;
            size_type bkt_ = 0u;
            size_type bkt_cnt_ = 0u;

            constexpr const_local_iterator(
                const hash_node_base* p,
                size_type b,
                size_type bc
            ) noexcept
                : cur_(p)
                , bkt_(b)
                , bkt_cnt_(bc)
            {
            }

        public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = val_t;
            using difference_type = hash_table::difference_type;
            using pointer = const val_t*;
            using reference = const val_t&;

            constexpr const_local_iterator() noexcept = default;

            constexpr const_local_iterator(const local_iterator& it) noexcept
                : cur_(it.cur_)
                , bkt_(it.bkt_)
                , bkt_cnt_(it.bkt_cnt_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return static_cast<const node_t*>(cur_)->data.val;
            }

            [[nodiscard]] constexpr pointer operator->() const noexcept
            {
                return std::addressof(static_cast<const node_t*>(cur_)->data.val);
            }

            constexpr const_local_iterator& operator++() noexcept
            {
                cur_ = cur_->next;
                if (cur_ != nullptr && (cur_->hash_code % bkt_cnt_) != bkt_)
                {
                    cur_ = nullptr;
                }
                return *this;
            }

            constexpr const_local_iterator operator++(int) noexcept
            {
                const_local_iterator tmp(*this);
                ++(*this);
                return tmp;
            }

            [[nodiscard]] constexpr bool operator==(const const_local_iterator& o) const noexcept
            {
                return cur_ == o.cur_;
            }
        };

        hash_node_base before_begin_;
        hash_node_base** buckets_ = nullptr;
        size_type bucket_count_ = 0u;
        size_type size_ = 0u;
        float max_load_ = 1.0f;
        [[no_unique_address]] hash_t hash_;
        [[no_unique_address]] eq_t eq_;
        [[no_unique_address]] node_alloc alloc_;

        [[nodiscard]] static constexpr size_type next_bucket_count(size_type min_b) noexcept
        {
            size_type n = 16u;
            while (n < min_b)
            {
                n *= 2u;
            }
            return n;
        }

        template <class... args>
        constexpr node_t* create_node(args&&... a)
        {
            node_t* n = node_traits::allocate(alloc_, 1u);
            node_alloc_guard<node_alloc> guard(alloc_, n);
            std::construct_at(n);
            node_traits::construct(alloc_, std::addressof(n->data.val), std::forward<args>(a)...);
            guard.release();
            n->hash_code = hash_(key_of_val()(n->data.val));
            n->next = nullptr;
            return n;
        }

        constexpr void destroy_node(node_t* n) noexcept
        {
            node_traits::destroy(alloc_, std::addressof(n->data.val));
            std::destroy_at(n);
            node_traits::deallocate(alloc_, n, 1u);
        }

        constexpr void deallocate_buckets() noexcept
        {
            if (buckets_ != nullptr)
            {
                bkt_alloc ba(alloc_);
                bkt_traits::deallocate(ba, buckets_, bucket_count_);
                buckets_ = nullptr;
                bucket_count_ = 0u;
            }
        }

        constexpr void link_node_in_buckets(
            hash_node_base* n,
            hash_node_base** bkts,
            size_type bcnt,
            hash_node_base& head
        ) noexcept
        {
            size_type b = n->hash_code % bcnt;
            if (bkts[b] != nullptr)
            {
                n->next = bkts[b]->next;
                bkts[b]->next = n;
            }
            else
            {
                hash_node_base* old_first = head.next;
                n->next = old_first;
                head.next = n;
                bkts[b] = std::addressof(head);
                if (old_first != nullptr)
                {
                    size_type old_b = old_first->hash_code % bcnt;
                    bkts[old_b] = n;
                }
            }
        }

        constexpr void rehash_to(size_type new_bc)
        {
            if (new_bc < 1u)
            {
                new_bc = 1u;
            }
            bkt_alloc ba(alloc_);
            hash_node_base** new_bkts = bkt_traits::allocate(ba, new_bc);
            for (size_type i = 0u; i < new_bc; ++i)
            {
                new_bkts[i] = nullptr;
            }
            hash_node_base* cur = before_begin_.next;
            before_begin_.next = nullptr;
            while (cur != nullptr)
            {
                hash_node_base* nxt = cur->next;
                cur->next = nullptr;
                link_node_in_buckets(cur, new_bkts, new_bc, before_begin_);
                cur = nxt;
            }
            deallocate_buckets();
            buckets_ = new_bkts;
            bucket_count_ = new_bc;
        }

        constexpr void ensure_buckets_for(size_type new_sz)
        {
            if (bucket_count_ == 0u)
            {
                rehash_to(16u);
                return;
            }
            if (static_cast<float>(new_sz) > max_load_ * static_cast<float>(bucket_count_))
            {
                rehash_to(bucket_count_ * 2u);
            }
        }

        constexpr hash_node_base* unlink_node(hash_node_base* target) noexcept
        {
            size_type b = target->hash_code % bucket_count_;
            hash_node_base* prev = buckets_[b];
            while (prev->next != target)
            {
                prev = prev->next;
            }
            hash_node_base* nxt = target->next;
            prev->next = nxt;
            if (prev == buckets_[b])
            {
                if (nxt == nullptr || (nxt->hash_code % bucket_count_) != b)
                {
                    buckets_[b] = nullptr;
                    if (nxt != nullptr)
                    {
                        buckets_[nxt->hash_code % bucket_count_] = prev;
                    }
                }
            }
            else if (nxt != nullptr && (nxt->hash_code % bucket_count_) != b)
            {
                buckets_[nxt->hash_code % bucket_count_] = prev;
            }
            --size_;
            target->next = nullptr;
            return nxt;
        }

        constexpr void steal_from(hash_table& other) noexcept
        {
            before_begin_.next = other.before_begin_.next;
            buckets_ = other.buckets_;
            bucket_count_ = other.bucket_count_;
            size_ = other.size_;
            max_load_ = other.max_load_;
            if (before_begin_.next != nullptr && buckets_ != nullptr && bucket_count_ != 0u)
            {
                size_type first_b = before_begin_.next->hash_code % bucket_count_;
                buckets_[first_b] = std::addressof(before_begin_);
            }
            other.before_begin_.next = nullptr;
            other.buckets_ = nullptr;
            other.bucket_count_ = 0u;
            other.size_ = 0u;
        }

        constexpr hash_table() noexcept(
            noexcept(hash_t()) && noexcept(eq_t()) && noexcept(alloc_t())
        )
            : hash_()
            , eq_()
            , alloc_()
        {
        }

        constexpr hash_table(
            size_type bcnt,
            const hash_t& h,
            const eq_t& eq,
            const alloc_t& a
        )
            : hash_(h)
            , eq_(eq)
            , alloc_(a)
        {
            if (bcnt > 0u)
            {
                rehash_to(next_bucket_count(bcnt));
            }
        }

        constexpr hash_table(const hash_table& other)
            : max_load_(other.max_load_)
            , hash_(other.hash_)
            , eq_(other.eq_)
            , alloc_(node_traits::select_on_container_copy_construction(other.alloc_))
        {
            copy_from(other);
        }

        constexpr hash_table(const hash_table& other, const alloc_t& a)
            : max_load_(other.max_load_)
            , hash_(other.hash_)
            , eq_(other.eq_)
            , alloc_(a)
        {
            copy_from(other);
        }

        constexpr hash_table(hash_table&& other) noexcept
            : hash_(std::move(other.hash_))
            , eq_(std::move(other.eq_))
            , alloc_(std::move(other.alloc_))
        {
            steal_from(other);
        }

        constexpr ~hash_table()
        {
            clear();
            deallocate_buckets();
        }

        constexpr void copy_from(const hash_table& other)
        {
            if (other.size_ == 0u)
            {
                return;
            }
            rehash_to(other.bucket_count_ > 0u ? other.bucket_count_ : 16u);
            for (const hash_node_base* p = other.before_begin_.next; p != nullptr; p = p->next)
            {
                node_t* n = create_node(static_cast<const node_t*>(p)->data.val);
                link_node_in_buckets(n, buckets_, bucket_count_, before_begin_);
                ++size_;
            }
        }

        constexpr void clear() noexcept
        {
            hash_node_base* cur = before_begin_.next;
            while (cur != nullptr)
            {
                hash_node_base* nxt = cur->next;
                destroy_node(static_cast<node_t*>(cur));
                cur = nxt;
            }
            before_begin_.next = nullptr;
            if (buckets_ != nullptr)
            {
                for (size_type i = 0u; i < bucket_count_; ++i)
                {
                    buckets_[i] = nullptr;
                }
            }
            size_ = 0u;
        }

        template <class k>
        [[nodiscard]] constexpr hash_node_base* find_node_with_hash(
            const k& key,
            size_t h
        ) const noexcept
        {
            if (bucket_count_ == 0u)
            {
                return nullptr;
            }
            size_type b = h % bucket_count_;
            hash_node_base* prev = buckets_[b];
            if (prev == nullptr)
            {
                return nullptr;
            }
            hash_node_base* cur = prev->next;
            while (cur != nullptr && (cur->hash_code % bucket_count_) == b)
            {
                if (cur->hash_code == h
                    && eq_(key_of_val()(static_cast<const node_t*>(cur)->data.val), key))
                {
                    return cur;
                }
                cur = cur->next;
            }
            return nullptr;
        }

        template <class k>
        [[nodiscard]] constexpr hash_node_base* find_node(const k& key) const noexcept
        {
            return find_node_with_hash(key, hash_(key));
        }

        constexpr std::pair<iterator, bool> insert_unique_node(node_t* n)
        {
            n->hash_code = hash_(key_of_val()(n->data.val));
            if (auto* existing = find_node_with_hash(key_of_val()(n->data.val), n->hash_code))
            {
                return std::pair<iterator, bool>(iterator(existing), false);
            }
            ensure_buckets_for(size_ + 1u);
            link_node_in_buckets(n, buckets_, bucket_count_, before_begin_);
            ++size_;
            return std::pair<iterator, bool>(iterator(n), true);
        }

        constexpr iterator insert_equal_node(node_t* n)
        {
            n->hash_code = hash_(key_of_val()(n->data.val));
            ensure_buckets_for(size_ + 1u);
            size_type b = n->hash_code % bucket_count_;
            if (auto* existing = find_node_with_hash(key_of_val()(n->data.val), n->hash_code))
            {
                n->next = existing->next;
                existing->next = n;
                if (n->next != nullptr && (n->next->hash_code % bucket_count_) != b)
                {
                    buckets_[n->next->hash_code % bucket_count_] = n;
                }
                ++size_;
                return iterator(n);
            }
            link_node_in_buckets(n, buckets_, bucket_count_, before_begin_);
            ++size_;
            return iterator(n);
        }

        template <class... args>
        constexpr std::pair<iterator, bool> emplace_unique(args&&... a)
        {
            node_t* n = create_node(std::forward<args>(a)...);
            auto res = insert_unique_node(n);
            if (!res.second)
            {
                destroy_node(n);
            }
            return res;
        }

        template <class... args>
        constexpr iterator emplace_equal(args&&... a)
        {
            node_t* n = create_node(std::forward<args>(a)...);
            return insert_equal_node(n);
        }

        constexpr iterator erase_pos(const_iterator pos) noexcept
        {
            hash_node_base* target = const_cast<hash_node_base*>(pos.cur_);
            hash_node_base* nxt = unlink_node(target);
            destroy_node(static_cast<node_t*>(target));
            return iterator(nxt);
        }

        constexpr node_t* extract_pos(const_iterator pos) noexcept
        {
            hash_node_base* target = const_cast<hash_node_base*>(pos.cur_);
            unlink_node(target);
            return static_cast<node_t*>(target);
        }

        constexpr void copy_assign(const hash_table& other)
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_copy_assignment::value)
            {
                if (alloc_ != other.alloc_)
                {
                    clear();
                    deallocate_buckets();
                    alloc_ = other.alloc_;
                    hash_ = other.hash_;
                    eq_ = other.eq_;
                    max_load_ = other.max_load_;
                    copy_from(other);
                    return;
                }
            }
            hash_table tmp(other, alloc_);
            clear();
            deallocate_buckets();
            hash_ = other.hash_;
            eq_ = other.eq_;
            max_load_ = other.max_load_;
            steal_from(tmp);
        }

        constexpr void move_assign(hash_table& other)
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_move_assignment::value)
            {
                clear();
                deallocate_buckets();
                alloc_ = std::move(other.alloc_);
                hash_ = std::move(other.hash_);
                eq_ = std::move(other.eq_);
                steal_from(other);
            }
            else if (alloc_ == other.alloc_)
            {
                clear();
                deallocate_buckets();
                hash_ = std::move(other.hash_);
                eq_ = std::move(other.eq_);
                steal_from(other);
            }
            else
            {
                hash_table tmp(alloc_);
                tmp.hash_ = other.hash_;
                tmp.eq_ = other.eq_;
                tmp.max_load_ = other.max_load_;
                for (hash_node_base* p = other.before_begin_.next; p != nullptr; p = p->next)
                {
                    node_t* n = tmp.create_node(std::move(static_cast<node_t*>(p)->data.val));
                    if constexpr (multi)
                    {
                        tmp.insert_equal_node(n);
                    }
                    else
                    {
                        tmp.insert_unique_node(n);
                    }
                }
                clear();
                deallocate_buckets();
                hash_ = tmp.hash_;
                eq_ = tmp.eq_;
                max_load_ = tmp.max_load_;
                steal_from(tmp);
            }
        }

        constexpr void swap_table(hash_table& other) noexcept
        {
            if (this == &other)
            {
                return;
            }
            if constexpr (node_traits::propagate_on_container_swap::value)
            {
                std::swap(alloc_, other.alloc_);
            }
            std::swap(hash_, other.hash_);
            std::swap(eq_, other.eq_);
            hash_table tmp;
            tmp.steal_from(*this);
            steal_from(other);
            other.steal_from(tmp);
        }
    };

    template <class node_t, class alloc_t>
    class hash_node_handle
    {
        template <class k, class v, class kov, class h, class e, class a, bool m>
        friend class hash_table;

        using node_alloc = typename std::allocator_traits<alloc_t>::template rebind_alloc<node_t>;
        using node_traits = std::allocator_traits<node_alloc>;

    protected:
        node_t* ptr_ = nullptr;
        [[no_unique_address]] std::optional<node_alloc> alloc_;

        constexpr void destroy_if_owned() noexcept
        {
            if (ptr_ != nullptr)
            {
                node_traits::destroy(*alloc_, std::addressof(ptr_->data.val));
                std::destroy_at(ptr_);
                node_traits::deallocate(*alloc_, ptr_, 1u);
                ptr_ = nullptr;
                alloc_.reset();
            }
        }

        constexpr hash_node_handle(node_t* p, const node_alloc& a)
            : ptr_(p)
            , alloc_(a)
        {
        }

    public:
        using allocator_type = alloc_t;

        constexpr hash_node_handle() noexcept = default;

        constexpr hash_node_handle(hash_node_handle&& other) noexcept
            : ptr_(other.ptr_)
            , alloc_(std::move(other.alloc_))
        {
            other.ptr_ = nullptr;
            other.alloc_.reset();
        }

        constexpr hash_node_handle& operator=(hash_node_handle&& other) noexcept
        {
            if (this != &other)
            {
                destroy_if_owned();
                ptr_ = other.ptr_;
                alloc_ = std::move(other.alloc_);
                other.ptr_ = nullptr;
                other.alloc_.reset();
            }
            return *this;
        }

        hash_node_handle(const hash_node_handle&) = delete;
        hash_node_handle& operator=(const hash_node_handle&) = delete;

        constexpr ~hash_node_handle()
        {
            destroy_if_owned();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return ptr_ == nullptr;
        }

        [[nodiscard]] constexpr explicit operator bool() const noexcept
        {
            return ptr_ != nullptr;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const
        {
            return allocator_type(*alloc_);
        }

        constexpr void swap(hash_node_handle& other) noexcept
        {
            std::swap(ptr_, other.ptr_);
            std::swap(alloc_, other.alloc_);
        }
    };

    template <class key_t, class mapped_t, class node_t, class alloc_t>
    class umap_node_handle : public hash_node_handle<node_t, alloc_t>
    {
        using base = hash_node_handle<node_t, alloc_t>;

        using base::base;

    public:
        using key_type = key_t;
        using mapped_type = mapped_t;

        constexpr umap_node_handle() noexcept = default;
        constexpr umap_node_handle(umap_node_handle&&) noexcept = default;
        constexpr umap_node_handle& operator=(umap_node_handle&&) noexcept = default;

        template <class k, class v, class kov, class h, class e, class a, bool m>
        friend class hash_table;

        [[nodiscard]] constexpr key_type& key() const noexcept
        {
            return const_cast<key_type&>(this->ptr_->data.val.first);
        }

        [[nodiscard]] constexpr mapped_type& mapped() const noexcept
        {
            return this->ptr_->data.val.second;
        }
    };

    template <class value_t, class node_t, class alloc_t>
    class uset_node_handle : public hash_node_handle<node_t, alloc_t>
    {
        using base = hash_node_handle<node_t, alloc_t>;

        using base::base;

    public:
        using value_type = value_t;

        constexpr uset_node_handle() noexcept = default;
        constexpr uset_node_handle(uset_node_handle&&) noexcept = default;
        constexpr uset_node_handle& operator=(uset_node_handle&&) noexcept = default;

        [[nodiscard]] constexpr value_type& value() const noexcept
        {
            return const_cast<value_type&>(this->ptr_->data.val);
        }
    };
}

export namespace std
{
    template <class iterator_t, class node_t>
    struct insert_return_type
    {
        iterator_t position;
        bool inserted = false;
        node_t node;

        constexpr insert_return_type(iterator_t pos, bool ins, node_t n)
            : position(pos)
            , inserted(ins)
            , node(std::move(n))
        {
        }
    };

    struct sorted_unique_t
    {
        explicit sorted_unique_t() = default;
    };

    inline constexpr sorted_unique_t sorted_unique = sorted_unique_t();

    struct sorted_equivalent_t
    {
        explicit sorted_equivalent_t() = default;
    };

    inline constexpr sorted_equivalent_t sorted_equivalent = sorted_equivalent_t();

    // -------------------------------------------------------------------------
    // std::map
    // -------------------------------------------------------------------------

    template <
        class key,
        class t,
        class compare = less<key>,
        class alloc = allocator<pair<const key, t>>>
    class map
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<const key, t>;
        using key_compare = compare;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using tree_t = luna::assoc_detail::rb_tree<
            key,
            value_type,
            luna::assoc_detail::map_key_of<key, value_type>,
            compare,
            alloc,
            false>;

        tree_t tree_;

        template <class k, class v, class c, class a>
        friend class multimap;

    public:
        using iterator = typename tree_t::iterator;
        using const_iterator = typename tree_t::const_iterator;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;
        using node_type = luna::assoc_detail::map_node_handle<
            key,
            t,
            typename tree_t::node_t,
            alloc>;
        using insert_return_type = std::insert_return_type<iterator, node_type>;

        class value_compare
        {
            friend class map;

        protected:
            compare comp;

            constexpr explicit value_compare(compare c)
                : comp(c)
            {
            }

        public:
            [[nodiscard]] constexpr bool operator()(
                const value_type& lhs,
                const value_type& rhs
            ) const
            {
                return comp(lhs.first, rhs.first);
            }
        };

        constexpr map() = default;

        constexpr explicit map(const compare& comp, const alloc& a = alloc())
            : tree_(comp, a)
        {
        }

        constexpr explicit map(const alloc& a)
            : tree_(compare(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr map(
            input_it first,
            input_it last,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(first, last);
        }

        constexpr map(const map& other) = default;

        constexpr map(const map& other, const alloc& a)
            : tree_(other.tree_, a)
        {
        }

        constexpr map(map&& other) noexcept = default;

        constexpr map(
            initializer_list<value_type> il,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr map(
            from_range_t,
            r&& rg,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert_range(std::forward<r>(rg));
        }

        constexpr ~map() = default;

        constexpr map& operator=(const map& other)
        {
            tree_.copy_assign(other.tree_);
            return *this;
        }

        constexpr map& operator=(map&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            tree_.move_assign(other.tree_);
            return *this;
        }

        constexpr map& operator=(initializer_list<value_type> il)
        {
            clear();
            insert(il.begin(), il.end());
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(tree_.alloc_);
        }

        [[nodiscard]] constexpr t& at(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                throw out_of_range("map::at");
            }
            return it->second;
        }

        [[nodiscard]] constexpr const t& at(const key& k) const
        {
            auto it = find(k);
            if (it == end())
            {
                throw out_of_range("map::at");
            }
            return it->second;
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr t& at(const k& x)
        {
            auto it = find(x);
            if (it == end())
            {
                throw out_of_range("map::at");
            }
            return it->second;
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr const t& at(const k& x) const
        {
            auto it = find(x);
            if (it == end())
            {
                throw out_of_range("map::at");
            }
            return it->second;
        }

        [[nodiscard]] constexpr t& operator[](const key& k)
        {
            return try_emplace(k).first->second;
        }

        [[nodiscard]] constexpr t& operator[](key&& k)
        {
            return try_emplace(std::move(k)).first->second;
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr t& operator[](k&& x)
        {
            return try_emplace(std::forward<k>(x)).first->second;
        }

        // C++29 P3091R6 lookup
        [[nodiscard]] constexpr optional<t&> lookup(const key& k) noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<t&>();
            }
            return optional<t&>(it->second);
        }

        [[nodiscard]] constexpr optional<const t&> lookup(const key& k) const noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<const t&>();
            }
            return optional<const t&>(it->second);
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr optional<t&> lookup(const k& x) noexcept
        {
            auto it = find(x);
            if (it == end())
            {
                return optional<t&>();
            }
            return optional<t&>(it->second);
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr optional<const t&> lookup(const k& x) const noexcept
        {
            auto it = find(x);
            if (it == end())
            {
                return optional<const t&>();
            }
            return optional<const t&>(it->second);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return tree_.end();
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
            return tree_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return tree_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return tree_t::node_traits::max_size(tree_.alloc_);
        }

        constexpr void clear() noexcept
        {
            tree_.clear();
        }

        constexpr pair<iterator, bool> insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr pair<iterator, bool> insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class p>
            requires is_constructible_v<value_type, p&&>
        constexpr pair<iterator, bool> insert(p&& x)
        {
            return emplace(std::forward<p>(x));
        }

        constexpr iterator insert(const_iterator, const value_type& value)
        {
            return emplace(value).first;
        }

        constexpr iterator insert(const_iterator, value_type&& value)
        {
            return emplace(std::move(value)).first;
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr insert_return_type insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return insert_return_type(end(), false, node_type());
            }
            auto res = tree_.insert_unique_node(nh.ptr_);
            if (res.second)
            {
                nh.ptr_ = nullptr;
                nh.alloc_.reset();
                return insert_return_type(res.first, true, node_type());
            }
            return insert_return_type(res.first, false, std::move(nh));
        }

        constexpr iterator insert(const_iterator, node_type&& nh)
        {
            return insert(std::move(nh)).position;
        }

        template <class m>
        constexpr pair<iterator, bool> insert_or_assign(const key& k, m&& obj)
        {
            auto it = find(k);
            if (it != end())
            {
                it->second = std::forward<m>(obj);
                return pair<iterator, bool>(it, false);
            }
            return try_emplace(k, std::forward<m>(obj));
        }

        template <class m>
        constexpr pair<iterator, bool> insert_or_assign(key&& k, m&& obj)
        {
            auto it = find(k);
            if (it != end())
            {
                it->second = std::forward<m>(obj);
                return pair<iterator, bool>(it, false);
            }
            return try_emplace(std::move(k), std::forward<m>(obj));
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            return tree_.emplace_unique(std::forward<args>(a)...);
        }

        template <class... args>
        constexpr iterator emplace_hint(const_iterator, args&&... a)
        {
            return tree_.emplace_unique(std::forward<args>(a)...).first;
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(const key& k, args&&... a)
        {
            auto it = find(k);
            if (it != end())
            {
                return pair<iterator, bool>(it, false);
            }
            return tree_.emplace_unique(
                piecewise_construct,
                forward_as_tuple(k),
                forward_as_tuple(std::forward<args>(a)...)
            );
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(key&& k, args&&... a)
        {
            auto it = find(k);
            if (it != end())
            {
                return pair<iterator, bool>(it, false);
            }
            return tree_.emplace_unique(
                piecewise_construct,
                forward_as_tuple(std::move(k)),
                forward_as_tuple(std::forward<args>(a)...)
            );
        }

        template <class k, class... args>
            requires luna::assoc_detail::is_transparent_v<compare>
                     && (!is_convertible_v<k&&, const_iterator>)
                     && (!is_convertible_v<k&&, iterator>)
        constexpr pair<iterator, bool> try_emplace(k&& x, args&&... a)
        {
            auto it = find(x);
            if (it != end())
            {
                return pair<iterator, bool>(it, false);
            }
            return tree_.emplace_unique(
                piecewise_construct,
                forward_as_tuple(std::forward<k>(x)),
                forward_as_tuple(std::forward<args>(a)...)
            );
        }

        constexpr iterator erase(const_iterator pos)
        {
            return tree_.erase_pos(pos);
        }

        constexpr iterator erase(iterator pos)
        {
            return tree_.erase_pos(const_iterator(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return iterator(const_cast<luna::assoc_detail::rb_node_base*>(last.cur_));
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        constexpr size_type erase(k&& x)
        {
            auto it = find(x);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr void swap(map& other) noexcept(
            alloc_traits::is_always_equal::value && is_nothrow_swappable_v<compare>
        )
        {
            tree_.swap_tree(other.tree_);
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(tree_.extract_pos(pos), tree_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        constexpr node_type extract(k&& x)
        {
            auto it = find(x);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class c2>
        constexpr void merge(map<key, t, c2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                if (find(cur->first) == end())
                {
                    auto* n = source.tree_.extract_pos(cur);
                    tree_.insert_unique_node(n);
                }
            }
        }

        template <class c2>
        constexpr void merge(map<key, t, c2, alloc>&& source)
        {
            merge(source);
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return find(k) != end() ? 1u : 0u;
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr size_type count(const k& x) const
        {
            return find(x) != end() ? 1u : 0u;
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            return iterator(tree_.find_node(k));
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(tree_.find_node(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr iterator find(const k& x)
        {
            return iterator(tree_.find_node(x));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr const_iterator find(const k& x) const
        {
            return const_iterator(tree_.find_node(x));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr bool contains(const k& x) const
        {
            return find(x) != end();
        }

        [[nodiscard]] constexpr iterator lower_bound(const key& k)
        {
            return iterator(tree_.lower_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(tree_.lower_bound_node(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr iterator lower_bound(const k& x)
        {
            return iterator(tree_.lower_bound_node(x));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr const_iterator lower_bound(const k& x) const
        {
            return const_iterator(tree_.lower_bound_node(x));
        }

        [[nodiscard]] constexpr iterator upper_bound(const key& k)
        {
            return iterator(tree_.upper_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(tree_.upper_bound_node(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr iterator upper_bound(const k& x)
        {
            return iterator(tree_.upper_bound_node(x));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr const_iterator upper_bound(const k& x) const
        {
            return const_iterator(tree_.upper_bound_node(x));
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            return pair<iterator, iterator>(lower_bound(k), upper_bound(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const k& x)
        {
            return pair<iterator, iterator>(lower_bound(x), upper_bound(x));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const k& x
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(x), upper_bound(x));
        }

        [[nodiscard]] constexpr key_compare key_comp() const
        {
            return tree_.comp_;
        }

        [[nodiscard]] constexpr value_compare value_comp() const
        {
            return value_compare(tree_.comp_);
        }
    };

    template <class key, class t, class compare, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const map<key, t, compare, alloc>& lhs,
        const map<key, t, compare, alloc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const map<key, t, compare, alloc>& lhs,
        const map<key, t, compare, alloc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class alloc>
    constexpr void swap(
        map<key, t, compare, alloc>& lhs,
        map<key, t, compare, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class compare, class alloc, class pred>
    constexpr typename map<key, t, compare, alloc>::size_type erase_if(
        map<key, t, compare, alloc>& c,
        pred p
    )
    {
        typename map<key, t, compare, alloc>::size_type removed = 0u;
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
    // std::multimap
    // -------------------------------------------------------------------------

    template <
        class key,
        class t,
        class compare = less<key>,
        class alloc = allocator<pair<const key, t>>>
    class multimap
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<const key, t>;
        using key_compare = compare;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using tree_t = luna::assoc_detail::rb_tree<
            key,
            value_type,
            luna::assoc_detail::map_key_of<key, value_type>,
            compare,
            alloc,
            true>;

        tree_t tree_;

    public:
        using iterator = typename tree_t::iterator;
        using const_iterator = typename tree_t::const_iterator;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;
        using node_type = luna::assoc_detail::map_node_handle<
            key,
            t,
            typename tree_t::node_t,
            alloc>;

        constexpr multimap() = default;

        constexpr explicit multimap(const compare& comp, const alloc& a = alloc())
            : tree_(comp, a)
        {
        }

        constexpr explicit multimap(const alloc& a)
            : tree_(compare(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr multimap(
            input_it first,
            input_it last,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(first, last);
        }

        constexpr multimap(const multimap& other) = default;

        constexpr multimap(const multimap& other, const alloc& a)
            : tree_(other.tree_, a)
        {
        }

        constexpr multimap(multimap&& other) noexcept = default;

        constexpr multimap(
            initializer_list<value_type> il,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(il.begin(), il.end());
        }

        constexpr ~multimap() = default;

        constexpr multimap& operator=(const multimap& other)
        {
            tree_.copy_assign(other.tree_);
            return *this;
        }

        constexpr multimap& operator=(multimap&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            tree_.move_assign(other.tree_);
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(tree_.alloc_);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return tree_.end();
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
            return tree_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return tree_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return tree_t::node_traits::max_size(tree_.alloc_);
        }

        constexpr void clear() noexcept
        {
            tree_.clear();
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            return tree_.emplace_equal(std::forward<args>(a)...);
        }

        template <class... args>
        constexpr iterator emplace_hint(const_iterator, args&&... a)
        {
            return tree_.emplace_equal(std::forward<args>(a)...);
        }

        constexpr iterator insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        constexpr iterator insert(const_iterator, const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(const_iterator, value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr iterator insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return end();
            }
            iterator res = tree_.insert_equal_node(nh.ptr_);
            nh.ptr_ = nullptr;
            nh.alloc_.reset();
            return res;
        }

        constexpr iterator insert(const_iterator, node_type&& nh)
        {
            return insert(std::move(nh));
        }

        constexpr iterator erase(const_iterator pos)
        {
            return tree_.erase_pos(pos);
        }

        constexpr iterator erase(iterator pos)
        {
            return tree_.erase_pos(const_iterator(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return iterator(const_cast<luna::assoc_detail::rb_node_base*>(last.cur_));
        }

        constexpr size_type erase(const key& k)
        {
            auto r = equal_range(k);
            size_type n = 0u;
            auto it = r.first;
            while (it != r.second)
            {
                it = erase(it);
                ++n;
            }
            return n;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(tree_.extract_pos(pos), tree_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class c2>
        constexpr void merge(multimap<key, t, c2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                auto* n = source.tree_.extract_pos(cur);
                tree_.insert_equal_node(n);
            }
        }

        template <class c2>
        constexpr void merge(multimap<key, t, c2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void swap(multimap& other) noexcept(
            alloc_traits::is_always_equal::value && is_nothrow_swappable_v<compare>
        )
        {
            tree_.swap_tree(other.tree_);
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            return iterator(tree_.find_node(k));
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(tree_.find_node(k));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            auto r = equal_range(k);
            size_type n = 0u;
            for (auto it = r.first; it != r.second; ++it)
            {
                ++n;
            }
            return n;
        }

        [[nodiscard]] constexpr iterator lower_bound(const key& k)
        {
            return iterator(tree_.lower_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(tree_.lower_bound_node(k));
        }

        [[nodiscard]] constexpr iterator upper_bound(const key& k)
        {
            return iterator(tree_.upper_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(tree_.upper_bound_node(k));
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            return pair<iterator, iterator>(lower_bound(k), upper_bound(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }
    };

    template <class key, class t, class compare, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const multimap<key, t, compare, alloc>& lhs,
        const multimap<key, t, compare, alloc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const multimap<key, t, compare, alloc>& lhs,
        const multimap<key, t, compare, alloc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class alloc>
    constexpr void swap(
        multimap<key, t, compare, alloc>& lhs,
        multimap<key, t, compare, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class compare, class alloc, class pred>
    constexpr typename multimap<key, t, compare, alloc>::size_type erase_if(
        multimap<key, t, compare, alloc>& c,
        pred p
    )
    {
        typename multimap<key, t, compare, alloc>::size_type removed = 0u;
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
    // std::set
    // -------------------------------------------------------------------------

    template <class key, class compare = less<key>, class alloc = allocator<key>>
    class set
    {
    public:
        using key_type = key;
        using value_type = key;
        using key_compare = compare;
        using value_compare = compare;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using tree_t = luna::assoc_detail::rb_tree<
            key,
            key,
            luna::assoc_detail::set_key_of<key>,
            compare,
            alloc,
            false>;

        tree_t tree_;

    public:
        using iterator = typename tree_t::const_iterator;
        using const_iterator = typename tree_t::const_iterator;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;
        using node_type = luna::assoc_detail::set_node_handle<
            key,
            typename tree_t::node_t,
            alloc>;
        using insert_return_type = std::insert_return_type<iterator, node_type>;

        constexpr set() = default;

        constexpr explicit set(const compare& comp, const alloc& a = alloc())
            : tree_(comp, a)
        {
        }

        constexpr explicit set(const alloc& a)
            : tree_(compare(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr set(
            input_it first,
            input_it last,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(first, last);
        }

        constexpr set(const set& other) = default;

        constexpr set(const set& other, const alloc& a)
            : tree_(other.tree_, a)
        {
        }

        constexpr set(set&& other) noexcept = default;

        constexpr set(
            initializer_list<value_type> il,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr set(
            from_range_t,
            r&& rg,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert_range(std::forward<r>(rg));
        }

        constexpr ~set() = default;

        constexpr set& operator=(const set& other)
        {
            tree_.copy_assign(other.tree_);
            return *this;
        }

        constexpr set& operator=(set&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            tree_.move_assign(other.tree_);
            return *this;
        }

        constexpr set& operator=(initializer_list<value_type> il)
        {
            clear();
            insert(il.begin(), il.end());
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(tree_.alloc_);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return tree_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return tree_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return tree_t::node_traits::max_size(tree_.alloc_);
        }

        constexpr void clear() noexcept
        {
            tree_.clear();
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            auto r = tree_.emplace_unique(std::forward<args>(a)...);
            return pair<iterator, bool>(const_iterator(r.first), r.second);
        }

        constexpr pair<iterator, bool> insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr pair<iterator, bool> insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr insert_return_type insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return insert_return_type(end(), false, node_type());
            }
            auto res = tree_.insert_unique_node(nh.ptr_);
            if (res.second)
            {
                nh.ptr_ = nullptr;
                nh.alloc_.reset();
                return insert_return_type(const_iterator(res.first), true, node_type());
            }
            return insert_return_type(const_iterator(res.first), false, std::move(nh));
        }

        constexpr iterator erase(const_iterator pos)
        {
            return const_iterator(tree_.erase_pos(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return last;
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(tree_.extract_pos(pos), tree_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class c2>
        constexpr void merge(set<key, c2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                if (find(*cur) == end())
                {
                    auto* n = source.tree_.extract_pos(cur);
                    tree_.insert_unique_node(n);
                }
            }
        }

        constexpr void swap(set& other) noexcept(
            alloc_traits::is_always_equal::value && is_nothrow_swappable_v<compare>
        )
        {
            tree_.swap_tree(other.tree_);
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(tree_.find_node(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr const_iterator find(const k& x) const
        {
            return const_iterator(tree_.find_node(x));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_v<compare>
        [[nodiscard]] constexpr bool contains(const k& x) const
        {
            return find(x) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return contains(k) ? 1u : 0u;
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(tree_.lower_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(tree_.upper_bound_node(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }
    };

    template <class key, class compare, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const set<key, compare, alloc>& lhs,
        const set<key, compare, alloc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const set<key, compare, alloc>& lhs,
        const set<key, compare, alloc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class alloc>
    constexpr void swap(
        set<key, compare, alloc>& lhs,
        set<key, compare, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class compare, class alloc, class pred>
    constexpr typename set<key, compare, alloc>::size_type erase_if(
        set<key, compare, alloc>& c,
        pred p
    )
    {
        typename set<key, compare, alloc>::size_type removed = 0u;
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
    // std::multiset
    // -------------------------------------------------------------------------

    template <class key, class compare = less<key>, class alloc = allocator<key>>
    class multiset
    {
    public:
        using key_type = key;
        using value_type = key;
        using key_compare = compare;
        using value_compare = compare;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using tree_t = luna::assoc_detail::rb_tree<
            key,
            key,
            luna::assoc_detail::set_key_of<key>,
            compare,
            alloc,
            true>;

        tree_t tree_;

    public:
        using iterator = typename tree_t::const_iterator;
        using const_iterator = typename tree_t::const_iterator;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;
        using node_type = luna::assoc_detail::set_node_handle<
            key,
            typename tree_t::node_t,
            alloc>;

        constexpr multiset() = default;

        constexpr explicit multiset(const compare& comp, const alloc& a = alloc())
            : tree_(comp, a)
        {
        }

        constexpr explicit multiset(const alloc& a)
            : tree_(compare(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr multiset(
            input_it first,
            input_it last,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(first, last);
        }

        constexpr multiset(const multiset& other) = default;

        constexpr multiset(const multiset& other, const alloc& a)
            : tree_(other.tree_, a)
        {
        }

        constexpr multiset(multiset&& other) noexcept = default;

        constexpr multiset(
            initializer_list<value_type> il,
            const compare& comp = compare(),
            const alloc& a = alloc()
        )
            : tree_(comp, a)
        {
            insert(il.begin(), il.end());
        }

        constexpr ~multiset() = default;

        constexpr multiset& operator=(const multiset& other)
        {
            tree_.copy_assign(other.tree_);
            return *this;
        }

        constexpr multiset& operator=(multiset&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            tree_.move_assign(other.tree_);
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(tree_.alloc_);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return tree_.begin();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return tree_.end();
        }

        [[nodiscard]] constexpr const_reverse_iterator rbegin() const noexcept
        {
            return const_reverse_iterator(end());
        }

        [[nodiscard]] constexpr const_reverse_iterator rend() const noexcept
        {
            return const_reverse_iterator(begin());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return tree_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return tree_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return tree_t::node_traits::max_size(tree_.alloc_);
        }

        constexpr void clear() noexcept
        {
            tree_.clear();
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            return const_iterator(tree_.emplace_equal(std::forward<args>(a)...));
        }

        constexpr iterator insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        constexpr iterator insert(const_iterator, const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(const_iterator, value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr iterator insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return end();
            }
            iterator res = const_iterator(tree_.insert_equal_node(nh.ptr_));
            nh.ptr_ = nullptr;
            nh.alloc_.reset();
            return res;
        }

        constexpr iterator insert(const_iterator, node_type&& nh)
        {
            return insert(std::move(nh));
        }

        constexpr iterator erase(const_iterator pos)
        {
            return const_iterator(tree_.erase_pos(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return last;
        }

        constexpr size_type erase(const key& k)
        {
            auto r = equal_range(k);
            size_type n = 0u;
            auto it = r.first;
            while (it != r.second)
            {
                it = erase(it);
                ++n;
            }
            return n;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(tree_.extract_pos(pos), tree_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class c2>
        constexpr void merge(multiset<key, c2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                auto* n = source.tree_.extract_pos(cur);
                tree_.insert_equal_node(n);
            }
        }

        template <class c2>
        constexpr void merge(multiset<key, c2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void swap(multiset& other) noexcept(
            alloc_traits::is_always_equal::value && is_nothrow_swappable_v<compare>
        )
        {
            tree_.swap_tree(other.tree_);
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(tree_.find_node(k));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            auto r = equal_range(k);
            size_type n = 0u;
            for (auto it = r.first; it != r.second; ++it)
            {
                ++n;
            }
            return n;
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(tree_.lower_bound_node(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(tree_.upper_bound_node(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }
    };

    template <class key, class compare, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const multiset<key, compare, alloc>& lhs,
        const multiset<key, compare, alloc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class alloc>
    [[nodiscard]] constexpr auto operator<=>(
        const multiset<key, compare, alloc>& lhs,
        const multiset<key, compare, alloc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class alloc>
    constexpr void swap(
        multiset<key, compare, alloc>& lhs,
        multiset<key, compare, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class compare, class alloc, class pred>
    constexpr typename multiset<key, compare, alloc>::size_type erase_if(
        multiset<key, compare, alloc>& c,
        pred p
    )
    {
        typename multiset<key, compare, alloc>::size_type removed = 0u;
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
    // std::unordered_map
    // -------------------------------------------------------------------------

    template <
        class key,
        class t,
        class hash = std::hash<key>,
        class key_equal = equal_to<key>,
        class alloc = allocator<pair<const key, t>>>
    class unordered_map
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<const key, t>;
        using hasher = hash;
        using key_equal_type = key_equal;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using table_t = luna::assoc_detail::hash_table<
            key,
            value_type,
            luna::assoc_detail::map_key_of<key, value_type>,
            hash,
            key_equal,
            alloc,
            false>;

        table_t table_;

    public:
        using iterator = typename table_t::iterator;
        using const_iterator = typename table_t::const_iterator;
        using local_iterator = typename table_t::local_iterator;
        using const_local_iterator = typename table_t::const_local_iterator;
        using node_type = luna::assoc_detail::umap_node_handle<
            key,
            t,
            typename table_t::node_t,
            alloc>;
        using insert_return_type = std::insert_return_type<iterator, node_type>;

        constexpr unordered_map() = default;

        constexpr explicit unordered_map(
            size_type bucket_count,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
        }

        constexpr explicit unordered_map(const alloc& a)
            : table_(0u, hash(), key_equal(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr unordered_map(
            input_it first,
            input_it last,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(first, last);
        }

        constexpr unordered_map(const unordered_map& other) = default;

        constexpr unordered_map(const unordered_map& other, const alloc& a)
            : table_(other.table_, a)
        {
        }

        constexpr unordered_map(unordered_map&& other) noexcept = default;

        constexpr unordered_map(
            initializer_list<value_type> il,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr unordered_map(
            from_range_t,
            r&& rg,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert_range(std::forward<r>(rg));
        }

        constexpr ~unordered_map() = default;

        constexpr unordered_map& operator=(const unordered_map& other)
        {
            table_.copy_assign(other.table_);
            return *this;
        }

        constexpr unordered_map& operator=(unordered_map&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            table_.move_assign(other.table_);
            return *this;
        }

        constexpr unordered_map& operator=(initializer_list<value_type> il)
        {
            clear();
            insert(il.begin(), il.end());
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(table_.alloc_);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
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
            return table_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return table_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return table_t::node_traits::max_size(table_.alloc_);
        }

        constexpr void clear() noexcept
        {
            table_.clear();
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            return table_.emplace_unique(std::forward<args>(a)...);
        }

        template <class... args>
        constexpr iterator emplace_hint(const_iterator, args&&... a)
        {
            return table_.emplace_unique(std::forward<args>(a)...).first;
        }

        constexpr pair<iterator, bool> insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr pair<iterator, bool> insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class p>
            requires is_constructible_v<value_type, p&&>
        constexpr pair<iterator, bool> insert(p&& x)
        {
            return emplace(std::forward<p>(x));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr insert_return_type insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return insert_return_type(end(), false, node_type());
            }
            auto res = table_.insert_unique_node(nh.ptr_);
            if (res.second)
            {
                nh.ptr_ = nullptr;
                nh.alloc_.reset();
                return insert_return_type(res.first, true, node_type());
            }
            return insert_return_type(res.first, false, std::move(nh));
        }

        constexpr iterator insert(const_iterator, node_type&& nh)
        {
            return insert(std::move(nh)).position;
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(const key& k, args&&... a)
        {
            auto it = find(k);
            if (it != end())
            {
                return pair<iterator, bool>(it, false);
            }
            return table_.emplace_unique(
                piecewise_construct,
                forward_as_tuple(k),
                forward_as_tuple(std::forward<args>(a)...)
            );
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(key&& k, args&&... a)
        {
            auto it = find(k);
            if (it != end())
            {
                return pair<iterator, bool>(it, false);
            }
            return table_.emplace_unique(
                piecewise_construct,
                forward_as_tuple(std::move(k)),
                forward_as_tuple(std::forward<args>(a)...)
            );
        }

        template <class m>
        constexpr pair<iterator, bool> insert_or_assign(const key& k, m&& obj)
        {
            auto it = find(k);
            if (it != end())
            {
                it->second = std::forward<m>(obj);
                return pair<iterator, bool>(it, false);
            }
            return try_emplace(k, std::forward<m>(obj));
        }

        template <class m>
        constexpr pair<iterator, bool> insert_or_assign(key&& k, m&& obj)
        {
            auto it = find(k);
            if (it != end())
            {
                it->second = std::forward<m>(obj);
                return pair<iterator, bool>(it, false);
            }
            return try_emplace(std::move(k), std::forward<m>(obj));
        }

        constexpr iterator erase(const_iterator pos)
        {
            return table_.erase_pos(pos);
        }

        constexpr iterator erase(iterator pos)
        {
            return table_.erase_pos(const_iterator(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return iterator(const_cast<luna::assoc_detail::hash_node_base*>(last.cur_));
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(table_.extract_pos(pos), table_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_map<key, t, h2, eq2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                if (find(cur->first) == end())
                {
                    auto* n = source.table_.extract_pos(cur);
                    table_.insert_unique_node(n);
                }
            }
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_map<key, t, h2, eq2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void swap(unordered_map& other) noexcept(
            alloc_traits::is_always_equal::value
            && is_nothrow_swappable_v<hash>
            && is_nothrow_swappable_v<key_equal>
        )
        {
            table_.swap_table(other.table_);
        }

        [[nodiscard]] constexpr t& at(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                throw out_of_range("unordered_map::at");
            }
            return it->second;
        }

        [[nodiscard]] constexpr const t& at(const key& k) const
        {
            auto it = find(k);
            if (it == end())
            {
                throw out_of_range("unordered_map::at");
            }
            return it->second;
        }

        [[nodiscard]] constexpr t& operator[](const key& k)
        {
            return try_emplace(k).first->second;
        }

        [[nodiscard]] constexpr t& operator[](key&& k)
        {
            return try_emplace(std::move(k)).first->second;
        }

        // C++29 P3091R6 lookup
        [[nodiscard]] constexpr optional<t&> lookup(const key& k) noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<t&>();
            }
            return optional<t&>(it->second);
        }

        [[nodiscard]] constexpr optional<const t&> lookup(const key& k) const noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<const t&>();
            }
            return optional<const t&>(it->second);
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_hash_v<hash, key_equal>
        [[nodiscard]] constexpr optional<t&> lookup(const k& x) noexcept
        {
            auto it = find(x);
            if (it == end())
            {
                return optional<t&>();
            }
            return optional<t&>(it->second);
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_hash_v<hash, key_equal>
        [[nodiscard]] constexpr optional<const t&> lookup(const k& x) const noexcept
        {
            auto it = find(x);
            if (it == end())
            {
                return optional<const t&>();
            }
            return optional<const t&>(it->second);
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            return iterator(table_.find_node(k));
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(table_.find_node(k));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_hash_v<hash, key_equal>
        [[nodiscard]] constexpr iterator find(const k& x)
        {
            return iterator(table_.find_node(x));
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_hash_v<hash, key_equal>
        [[nodiscard]] constexpr const_iterator find(const k& x) const
        {
            return const_iterator(table_.find_node(x));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        template <class k>
            requires luna::assoc_detail::is_transparent_hash_v<hash, key_equal>
        [[nodiscard]] constexpr bool contains(const k& x) const
        {
            return find(x) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return contains(k) ? 1u : 0u;
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return pair<iterator, iterator>(end(), end());
            }
            auto nxt = it;
            ++nxt;
            return pair<iterator, iterator>(it, nxt);
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            auto it = find(k);
            if (it == end())
            {
                return pair<const_iterator, const_iterator>(end(), end());
            }
            auto nxt = it;
            ++nxt;
            return pair<const_iterator, const_iterator>(it, nxt);
        }

        [[nodiscard]] constexpr size_type bucket_count() const noexcept
        {
            return table_.bucket_count_;
        }

        [[nodiscard]] constexpr size_type bucket_size(size_type n) const noexcept
        {
            if (n >= table_.bucket_count_ || table_.buckets_[n] == nullptr)
            {
                return 0u;
            }
            size_type cnt = 0u;
            auto* cur = table_.buckets_[n]->next;
            while (cur != nullptr && (cur->hash_code % table_.bucket_count_) == n)
            {
                ++cnt;
                cur = cur->next;
            }
            return cnt;
        }

        [[nodiscard]] constexpr size_type bucket(const key& k) const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0u;
            }
            return table_.hash_(k) % table_.bucket_count_;
        }

        [[nodiscard]] constexpr local_iterator begin(size_type n) noexcept
        {
            if (n >= table_.bucket_count_ || table_.buckets_[n] == nullptr)
            {
                return local_iterator(nullptr, n, table_.bucket_count_);
            }
            return local_iterator(table_.buckets_[n]->next, n, table_.bucket_count_);
        }

        [[nodiscard]] constexpr local_iterator end(size_type n) noexcept
        {
            return local_iterator(nullptr, n, table_.bucket_count_);
        }

        [[nodiscard]] constexpr float load_factor() const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0.0f;
            }
            return static_cast<float>(table_.size_) / static_cast<float>(table_.bucket_count_);
        }

        [[nodiscard]] constexpr float max_load_factor() const noexcept
        {
            return table_.max_load_;
        }

        constexpr void max_load_factor(float ml) noexcept
        {
            if (ml > 0.0f)
            {
                table_.max_load_ = ml;
            }
        }

        constexpr void rehash(size_type count)
        {
            size_type min_needed = static_cast<size_type>(
                static_cast<float>(table_.size_) / table_.max_load_
            ) + 1u;
            size_type target = count > min_needed ? count : min_needed;
            size_type nb = table_t::next_bucket_count(target);
            if (nb > table_.bucket_count_ || count > table_.bucket_count_)
            {
                table_.rehash_to(nb);
            }
        }

        constexpr void reserve(size_type count)
        {
            size_type needed = static_cast<size_type>(
                static_cast<float>(count) / table_.max_load_
            ) + 1u;
            if (needed > table_.bucket_count_)
            {
                rehash(needed);
            }
        }
    };

    template <class key, class t, class hash, class eq, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const unordered_map<key, t, hash, eq, alloc>& lhs,
        const unordered_map<key, t, hash, eq, alloc>& rhs
    )
    {
        if (lhs.size() != rhs.size())
        {
            return false;
        }
        for (const auto& kv : lhs)
        {
            auto it = rhs.find(kv.first);
            if (it == rhs.end() || !(it->second == kv.second))
            {
                return false;
            }
        }
        return true;
    }

    template <class key, class t, class hash, class eq, class alloc>
    constexpr void swap(
        unordered_map<key, t, hash, eq, alloc>& lhs,
        unordered_map<key, t, hash, eq, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class hash, class eq, class alloc, class pred>
    constexpr typename unordered_map<key, t, hash, eq, alloc>::size_type erase_if(
        unordered_map<key, t, hash, eq, alloc>& c,
        pred p
    )
    {
        typename unordered_map<key, t, hash, eq, alloc>::size_type removed = 0u;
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
    // std::unordered_multimap
    // -------------------------------------------------------------------------

    template <
        class key,
        class t,
        class hash = std::hash<key>,
        class key_equal = equal_to<key>,
        class alloc = allocator<pair<const key, t>>>
    class unordered_multimap
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<const key, t>;
        using hasher = hash;
        using key_equal_type = key_equal;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using table_t = luna::assoc_detail::hash_table<
            key,
            value_type,
            luna::assoc_detail::map_key_of<key, value_type>,
            hash,
            key_equal,
            alloc,
            true>;

        table_t table_;

    public:
        using iterator = typename table_t::iterator;
        using const_iterator = typename table_t::const_iterator;
        using node_type = luna::assoc_detail::umap_node_handle<
            key,
            t,
            typename table_t::node_t,
            alloc>;

        constexpr unordered_multimap() = default;

        constexpr explicit unordered_multimap(const alloc& a)
            : table_(0u, hash(), key_equal(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr unordered_multimap(
            input_it first,
            input_it last,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(first, last);
        }

        constexpr unordered_multimap(
            initializer_list<value_type> il,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(il.begin(), il.end());
        }

        constexpr unordered_multimap(const unordered_multimap&) = default;
        constexpr unordered_multimap(unordered_multimap&&) noexcept = default;

        constexpr unordered_multimap& operator=(const unordered_multimap& other)
        {
            table_.copy_assign(other.table_);
            return *this;
        }

        constexpr unordered_multimap& operator=(unordered_multimap&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            table_.move_assign(other.table_);
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(table_.alloc_);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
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
            return table_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return table_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return table_t::node_traits::max_size(table_.alloc_);
        }

        constexpr void clear() noexcept
        {
            table_.clear();
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            return table_.emplace_equal(std::forward<args>(a)...);
        }

        constexpr iterator insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr iterator insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return end();
            }
            iterator res = table_.insert_equal_node(nh.ptr_);
            nh.ptr_ = nullptr;
            nh.alloc_.reset();
            return res;
        }

        constexpr iterator erase(const_iterator pos)
        {
            return table_.erase_pos(pos);
        }

        constexpr iterator erase(iterator pos)
        {
            return table_.erase_pos(const_iterator(pos));
        }

        constexpr iterator erase(const_iterator first, const_iterator last)
        {
            while (first != last)
            {
                first = erase(first);
            }
            return iterator(const_cast<luna::assoc_detail::hash_node_base*>(last.cur_));
        }

        constexpr size_type erase(const key& k)
        {
            auto r = equal_range(k);
            size_type n = 0u;
            auto it = r.first;
            while (it != r.second)
            {
                it = erase(it);
                ++n;
            }
            return n;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(table_.extract_pos(pos), table_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_multimap<key, t, h2, eq2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                auto* n = source.table_.extract_pos(cur);
                table_.insert_equal_node(n);
            }
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_multimap<key, t, h2, eq2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void swap(unordered_multimap& other) noexcept
        {
            table_.swap_table(other.table_);
        }

        [[nodiscard]] constexpr size_type bucket_count() const noexcept
        {
            return table_.bucket_count_;
        }

        [[nodiscard]] constexpr size_type bucket_size(size_type n) const noexcept
        {
            if (n >= table_.bucket_count_ || table_.buckets_[n] == nullptr)
            {
                return 0u;
            }
            size_type cnt = 0u;
            auto* cur = table_.buckets_[n]->next;
            while (cur != nullptr && (cur->hash_code % table_.bucket_count_) == n)
            {
                ++cnt;
                cur = cur->next;
            }
            return cnt;
        }

        [[nodiscard]] constexpr size_type bucket(const key& k) const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0u;
            }
            return table_.hash_(k) % table_.bucket_count_;
        }

        [[nodiscard]] constexpr float load_factor() const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0.0f;
            }
            return static_cast<float>(table_.size_) / static_cast<float>(table_.bucket_count_);
        }

        [[nodiscard]] constexpr float max_load_factor() const noexcept
        {
            return table_.max_load_;
        }

        constexpr void max_load_factor(float ml) noexcept
        {
            if (ml > 0.0f)
            {
                table_.max_load_ = ml;
            }
        }

        constexpr void rehash(size_type count)
        {
            size_type min_needed = static_cast<size_type>(
                static_cast<float>(table_.size_) / table_.max_load_
            ) + 1u;
            size_type target = count > min_needed ? count : min_needed;
            size_type nb = table_t::next_bucket_count(target);
            if (nb > table_.bucket_count_ || count > table_.bucket_count_)
            {
                table_.rehash_to(nb);
            }
        }

        constexpr void reserve(size_type count)
        {
            size_type needed = static_cast<size_type>(
                static_cast<float>(count) / table_.max_load_
            ) + 1u;
            if (needed > table_.bucket_count_)
            {
                rehash(needed);
            }
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            return iterator(table_.find_node(k));
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(table_.find_node(k));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            auto first = find(k);
            if (first == end())
            {
                return pair<iterator, iterator>(end(), end());
            }
            auto last = first;
            while (last != end() && table_.eq_(last->first, k))
            {
                ++last;
            }
            return pair<iterator, iterator>(first, last);
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            auto first = find(k);
            if (first == end())
            {
                return pair<const_iterator, const_iterator>(end(), end());
            }
            auto last = first;
            while (last != end() && table_.eq_(last->first, k))
            {
                ++last;
            }
            return pair<const_iterator, const_iterator>(first, last);
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            auto r = equal_range(k);
            size_type n = 0u;
            for (auto it = r.first; it != r.second; ++it)
            {
                ++n;
            }
            return n;
        }
    };

    template <class key, class t, class hash, class eq, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const unordered_multimap<key, t, hash, eq, alloc>& lhs,
        const unordered_multimap<key, t, hash, eq, alloc>& rhs
    )
    {
        if (lhs.size() != rhs.size())
        {
            return false;
        }
        for (auto it = lhs.begin(); it != lhs.end();)
        {
            auto lrange = lhs.equal_range(it->first);
            auto rrange = rhs.equal_range(it->first);
            if (distance(lrange.first, lrange.second) != distance(rrange.first, rrange.second))
            {
                return false;
            }
            if (!is_permutation(lrange.first, lrange.second, rrange.first, rrange.second))
            {
                return false;
            }
            it = lrange.second;
        }
        return true;
    }

    template <class key, class t, class hash, class eq, class alloc>
    constexpr void swap(
        unordered_multimap<key, t, hash, eq, alloc>& lhs,
        unordered_multimap<key, t, hash, eq, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class hash, class eq, class alloc, class pred>
    constexpr typename unordered_multimap<key, t, hash, eq, alloc>::size_type erase_if(
        unordered_multimap<key, t, hash, eq, alloc>& c,
        pred p
    )
    {
        typename unordered_multimap<key, t, hash, eq, alloc>::size_type removed = 0u;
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
    // std::unordered_set
    // -------------------------------------------------------------------------

    template <
        class key,
        class hash = std::hash<key>,
        class key_equal = equal_to<key>,
        class alloc = allocator<key>>
    class unordered_set
    {
    public:
        using key_type = key;
        using value_type = key;
        using hasher = hash;
        using key_equal_type = key_equal;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using table_t = luna::assoc_detail::hash_table<
            key,
            key,
            luna::assoc_detail::set_key_of<key>,
            hash,
            key_equal,
            alloc,
            false>;

        table_t table_;

    public:
        using iterator = typename table_t::const_iterator;
        using const_iterator = typename table_t::const_iterator;
        using node_type = luna::assoc_detail::uset_node_handle<
            key,
            typename table_t::node_t,
            alloc>;
        using insert_return_type = std::insert_return_type<iterator, node_type>;

        constexpr unordered_set() = default;

        constexpr explicit unordered_set(
            size_type bucket_count,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
        }

        constexpr explicit unordered_set(const alloc& a)
            : table_(0u, hash(), key_equal(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr unordered_set(
            input_it first,
            input_it last,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(first, last);
        }

        constexpr unordered_set(const unordered_set&) = default;

        constexpr unordered_set(const unordered_set& other, const alloc& a)
            : table_(other.table_, a)
        {
        }

        constexpr unordered_set(unordered_set&&) noexcept = default;

        constexpr unordered_set(
            initializer_list<value_type> il,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr unordered_set(
            from_range_t,
            r&& rg,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert_range(std::forward<r>(rg));
        }

        constexpr ~unordered_set() = default;

        constexpr unordered_set& operator=(const unordered_set& other)
        {
            table_.copy_assign(other.table_);
            return *this;
        }

        constexpr unordered_set& operator=(unordered_set&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            table_.move_assign(other.table_);
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(table_.alloc_);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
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
            return table_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return table_.size_;
        }

        constexpr void clear() noexcept
        {
            table_.clear();
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            auto r = table_.emplace_unique(std::forward<args>(a)...);
            return pair<iterator, bool>(const_iterator(r.first), r.second);
        }

        constexpr pair<iterator, bool> insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr pair<iterator, bool> insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        template <class r>
            requires ranges::input_range<r>
        constexpr void insert_range(r&& rg)
        {
            for (auto&& v : rg)
            {
                emplace(std::forward<decltype(v)>(v));
            }
        }

        constexpr insert_return_type insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return insert_return_type(end(), false, node_type());
            }
            auto res = table_.insert_unique_node(nh.ptr_);
            if (res.second)
            {
                nh.ptr_ = nullptr;
                nh.alloc_.reset();
                return insert_return_type(const_iterator(res.first), true, node_type());
            }
            return insert_return_type(const_iterator(res.first), false, std::move(nh));
        }

        constexpr iterator erase(const_iterator pos)
        {
            return const_iterator(table_.erase_pos(pos));
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(table_.extract_pos(pos), table_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        constexpr void swap(unordered_set& other) noexcept(
            alloc_traits::is_always_equal::value
            && is_nothrow_swappable_v<hash>
            && is_nothrow_swappable_v<key_equal>
        )
        {
            table_.swap_table(other.table_);
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(table_.find_node(k));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return contains(k) ? 1u : 0u;
        }

        [[nodiscard]] constexpr size_type bucket_count() const noexcept
        {
            return table_.bucket_count_;
        }

        [[nodiscard]] constexpr size_type bucket_size(size_type n) const noexcept
        {
            if (n >= table_.bucket_count_ || table_.buckets_[n] == nullptr)
            {
                return 0u;
            }
            size_type cnt = 0u;
            auto* cur = table_.buckets_[n]->next;
            while (cur != nullptr && (cur->hash_code % table_.bucket_count_) == n)
            {
                ++cnt;
                cur = cur->next;
            }
            return cnt;
        }

        [[nodiscard]] constexpr size_type bucket(const key& k) const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0u;
            }
            return table_.hash_(k) % table_.bucket_count_;
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            auto it = find(k);
            if (it == end())
            {
                return pair<const_iterator, const_iterator>(end(), end());
            }
            auto nxt = it;
            ++nxt;
            return pair<const_iterator, const_iterator>(it, nxt);
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_set<key, h2, eq2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                if (!contains(*cur))
                {
                    auto* n = source.table_.extract_pos(cur);
                    table_.insert_unique_node(n);
                }
            }
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_set<key, h2, eq2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void rehash(size_type count)
        {
            size_type min_needed = static_cast<size_type>(
                static_cast<float>(table_.size_) / table_.max_load_
            ) + 1u;
            size_type target = count > min_needed ? count : min_needed;
            size_type nb = table_t::next_bucket_count(target);
            if (nb > table_.bucket_count_ || count > table_.bucket_count_)
            {
                table_.rehash_to(nb);
            }
        }

        constexpr void reserve(size_type count)
        {
            size_type needed = static_cast<size_type>(
                static_cast<float>(count) / table_.max_load_
            ) + 1u;
            if (needed > table_.bucket_count_)
            {
                rehash(needed);
            }
        }
    };

    template <class key, class hash, class eq, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const unordered_set<key, hash, eq, alloc>& lhs,
        const unordered_set<key, hash, eq, alloc>& rhs
    )
    {
        if (lhs.size() != rhs.size())
        {
            return false;
        }
        for (const auto& v : lhs)
        {
            if (!rhs.contains(v))
            {
                return false;
            }
        }
        return true;
    }

    template <class key, class hash, class eq, class alloc>
    constexpr void swap(
        unordered_set<key, hash, eq, alloc>& lhs,
        unordered_set<key, hash, eq, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class hash, class eq, class alloc, class pred>
    constexpr typename unordered_set<key, hash, eq, alloc>::size_type erase_if(
        unordered_set<key, hash, eq, alloc>& c,
        pred p
    )
    {
        typename unordered_set<key, hash, eq, alloc>::size_type removed = 0u;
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
    // std::unordered_multiset
    // -------------------------------------------------------------------------

    template <
        class key,
        class hash = std::hash<key>,
        class key_equal = equal_to<key>,
        class alloc = allocator<key>>
    class unordered_multiset
    {
    public:
        using key_type = key;
        using value_type = key;
        using hasher = hash;
        using key_equal_type = key_equal;
        using allocator_type = alloc;
        using alloc_traits = allocator_traits<alloc>;
        using size_type = typename alloc_traits::size_type;
        using difference_type = typename alloc_traits::difference_type;
        using reference = value_type&;
        using const_reference = const value_type&;
        using pointer = typename alloc_traits::pointer;
        using const_pointer = typename alloc_traits::const_pointer;

    private:
        using table_t = luna::assoc_detail::hash_table<
            key,
            key,
            luna::assoc_detail::set_key_of<key>,
            hash,
            key_equal,
            alloc,
            true>;

        table_t table_;

    public:
        using iterator = typename table_t::const_iterator;
        using const_iterator = typename table_t::const_iterator;
        using node_type = luna::assoc_detail::uset_node_handle<
            key,
            typename table_t::node_t,
            alloc>;

        constexpr unordered_multiset() = default;

        constexpr explicit unordered_multiset(const alloc& a)
            : table_(0u, hash(), key_equal(), a)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr unordered_multiset(
            input_it first,
            input_it last,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(first, last);
        }

        constexpr unordered_multiset(
            initializer_list<value_type> il,
            size_type bucket_count = 0u,
            const hash& h = hash(),
            const key_equal& eq = key_equal(),
            const alloc& a = alloc()
        )
            : table_(bucket_count, h, eq, a)
        {
            insert(il.begin(), il.end());
        }

        constexpr unordered_multiset(const unordered_multiset&) = default;
        constexpr unordered_multiset(unordered_multiset&&) noexcept = default;

        constexpr unordered_multiset& operator=(const unordered_multiset& other)
        {
            table_.copy_assign(other.table_);
            return *this;
        }

        constexpr unordered_multiset& operator=(unordered_multiset&& other) noexcept(
            alloc_traits::propagate_on_container_move_assignment::value
            || alloc_traits::is_always_equal::value
        )
        {
            table_.move_assign(other.table_);
            return *this;
        }

        [[nodiscard]] constexpr allocator_type get_allocator() const noexcept
        {
            return allocator_type(table_.alloc_);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return const_iterator(table_.before_begin_.next);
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
            return table_.size_ == 0u;
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return table_.size_;
        }

        [[nodiscard]] constexpr size_type max_size() const noexcept
        {
            return table_t::node_traits::max_size(table_.alloc_);
        }

        constexpr void clear() noexcept
        {
            table_.clear();
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            return const_iterator(table_.emplace_equal(std::forward<args>(a)...));
        }

        constexpr iterator insert(const value_type& value)
        {
            return emplace(value);
        }

        constexpr iterator insert(value_type&& value)
        {
            return emplace(std::move(value));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr iterator insert(node_type&& nh)
        {
            if (nh.empty())
            {
                return end();
            }
            iterator res = const_iterator(table_.insert_equal_node(nh.ptr_));
            nh.ptr_ = nullptr;
            nh.alloc_.reset();
            return res;
        }

        constexpr iterator erase(const_iterator pos)
        {
            return const_iterator(table_.erase_pos(pos));
        }

        constexpr size_type erase(const key& k)
        {
            auto r = equal_range(k);
            size_type n = 0u;
            auto it = r.first;
            while (it != r.second)
            {
                it = erase(it);
                ++n;
            }
            return n;
        }

        constexpr node_type extract(const_iterator pos)
        {
            return node_type(table_.extract_pos(pos), table_.alloc_);
        }

        constexpr node_type extract(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return node_type();
            }
            return extract(it);
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_multiset<key, h2, eq2, alloc>& source)
        {
            if (static_cast<void*>(this) == static_cast<void*>(&source))
            {
                return;
            }
            auto it = source.begin();
            while (it != source.end())
            {
                auto cur = it;
                ++it;
                auto* n = source.table_.extract_pos(cur);
                table_.insert_equal_node(n);
            }
        }

        template <class h2, class eq2>
        constexpr void merge(unordered_multiset<key, h2, eq2, alloc>&& source)
        {
            merge(source);
        }

        constexpr void swap(unordered_multiset& other) noexcept
        {
            table_.swap_table(other.table_);
        }

        [[nodiscard]] constexpr size_type bucket_count() const noexcept
        {
            return table_.bucket_count_;
        }

        [[nodiscard]] constexpr size_type bucket_size(size_type n) const noexcept
        {
            if (n >= table_.bucket_count_ || table_.buckets_[n] == nullptr)
            {
                return 0u;
            }
            size_type cnt = 0u;
            auto* cur = table_.buckets_[n]->next;
            while (cur != nullptr && (cur->hash_code % table_.bucket_count_) == n)
            {
                ++cnt;
                cur = cur->next;
            }
            return cnt;
        }

        [[nodiscard]] constexpr size_type bucket(const key& k) const noexcept
        {
            if (table_.bucket_count_ == 0u)
            {
                return 0u;
            }
            return table_.hash_(k) % table_.bucket_count_;
        }

        constexpr void rehash(size_type count)
        {
            size_type min_needed = static_cast<size_type>(
                static_cast<float>(table_.size_) / table_.max_load_
            ) + 1u;
            size_type target = count > min_needed ? count : min_needed;
            size_type nb = table_t::next_bucket_count(target);
            if (nb > table_.bucket_count_ || count > table_.bucket_count_)
            {
                table_.rehash_to(nb);
            }
        }

        constexpr void reserve(size_type count)
        {
            size_type needed = static_cast<size_type>(
                static_cast<float>(count) / table_.max_load_
            ) + 1u;
            if (needed > table_.bucket_count_)
            {
                rehash(needed);
            }
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            return const_iterator(table_.find_node(k));
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            auto first = find(k);
            if (first == end())
            {
                return pair<const_iterator, const_iterator>(end(), end());
            }
            auto last = first;
            while (last != end() && table_.eq_(*last, k))
            {
                ++last;
            }
            return pair<const_iterator, const_iterator>(first, last);
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            auto r = equal_range(k);
            size_type n = 0u;
            for (auto it = r.first; it != r.second; ++it)
            {
                ++n;
            }
            return n;
        }
    };

    template <class key, class hash, class eq, class alloc>
    [[nodiscard]] constexpr bool operator==(
        const unordered_multiset<key, hash, eq, alloc>& lhs,
        const unordered_multiset<key, hash, eq, alloc>& rhs
    )
    {
        if (lhs.size() != rhs.size())
        {
            return false;
        }
        for (auto it = lhs.begin(); it != lhs.end();)
        {
            auto lrange = lhs.equal_range(*it);
            auto rrange = rhs.equal_range(*it);
            if (distance(lrange.first, lrange.second) != distance(rrange.first, rrange.second))
            {
                return false;
            }
            it = lrange.second;
        }
        return true;
    }

    template <class key, class hash, class eq, class alloc>
    constexpr void swap(
        unordered_multiset<key, hash, eq, alloc>& lhs,
        unordered_multiset<key, hash, eq, alloc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class hash, class eq, class alloc, class pred>
    constexpr typename unordered_multiset<key, hash, eq, alloc>::size_type erase_if(
        unordered_multiset<key, hash, eq, alloc>& c,
        pred p
    )
    {
        typename unordered_multiset<key, hash, eq, alloc>::size_type removed = 0u;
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
    // C++23/26 flat_map, flat_multimap, flat_set, flat_multiset
    // -------------------------------------------------------------------------

    template <
        class key,
        class t,
        class compare = less<key>,
        class key_container = vector<key>,
        class mapped_container = vector<t>>
    class flat_map
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<key_type, mapped_type>;
        using key_compare = compare;
        using key_container_type = key_container;
        using mapped_container_type = mapped_container;
        using size_type = typename key_container::size_type;
        using difference_type = typename key_container::difference_type;
        using reference = pair<const key_type&, mapped_type&>;
        using const_reference = pair<const key_type&, const mapped_type&>;

        struct containers
        {
            key_container_type keys;
            mapped_container_type values;

            constexpr containers() = default;

            constexpr containers(key_container_type k, mapped_container_type v)
                : keys(std::move(k))
                , values(std::move(v))
            {
            }
        };

    private:
        struct arrow_proxy
        {
            reference ref;

            constexpr explicit arrow_proxy(reference r) noexcept
                : ref(r)
            {
            }

            [[nodiscard]] constexpr reference* operator->() noexcept
            {
                return addressof(ref);
            }
        };

        struct const_arrow_proxy
        {
            const_reference ref;

            constexpr explicit const_arrow_proxy(const_reference r) noexcept
                : ref(r)
            {
            }

            [[nodiscard]] constexpr const const_reference* operator->() const noexcept
            {
                return addressof(ref);
            }
        };

    public:
        class const_iterator;

        class iterator
        {
            friend class flat_map;
            friend class const_iterator;

            key_container* keys_ = nullptr;
            mapped_container* vals_ = nullptr;
            size_type idx_ = 0u;

            constexpr iterator(key_container* k, mapped_container* v, size_type i) noexcept
                : keys_(k)
                , vals_(v)
                , idx_(i)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = flat_map::value_type;
            using difference_type = flat_map::difference_type;
            using reference = flat_map::reference;

            constexpr iterator() noexcept = default;

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return reference((*keys_)[idx_], (*vals_)[idx_]);
            }

            [[nodiscard]] constexpr arrow_proxy operator->() const noexcept
            {
                return arrow_proxy(operator*());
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
            friend class flat_map;

            const key_container* keys_ = nullptr;
            const mapped_container* vals_ = nullptr;
            size_type idx_ = 0u;

            constexpr const_iterator(
                const key_container* k,
                const mapped_container* v,
                size_type i
            ) noexcept
                : keys_(k)
                , vals_(v)
                , idx_(i)
            {
            }

        public:
            using iterator_category = random_access_iterator_tag;
            using value_type = flat_map::value_type;
            using difference_type = flat_map::difference_type;
            using reference = flat_map::const_reference;

            constexpr const_iterator() noexcept = default;

            constexpr const_iterator(const iterator& it) noexcept
                : keys_(it.keys_)
                , vals_(it.vals_)
                , idx_(it.idx_)
            {
            }

            [[nodiscard]] constexpr reference operator*() const noexcept
            {
                return reference((*keys_)[idx_], (*vals_)[idx_]);
            }

            [[nodiscard]] constexpr const_arrow_proxy operator->() const noexcept
            {
                return const_arrow_proxy(operator*());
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
        containers c_;
        [[no_unique_address]] compare comp_;

        template <class k>
        [[nodiscard]] constexpr size_type lower_idx(const k& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.keys.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(c_.keys[mid], x))
                {
                    lo = mid + 1u;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }

        template <class k>
        [[nodiscard]] constexpr size_type upper_idx(const k& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.keys.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(x, c_.keys[mid]))
                {
                    hi = mid;
                }
                else
                {
                    lo = mid + 1u;
                }
            }
            return lo;
        }

    public:
        constexpr flat_map()
            : c_()
            , comp_()
        {
        }

        constexpr explicit flat_map(const compare& comp)
            : c_()
            , comp_(comp)
        {
        }

        constexpr flat_map(
            key_container_type key_cont,
            mapped_container_type mapped_cont,
            const compare& comp = compare()
        )
            : c_(std::move(key_cont), std::move(mapped_cont))
            , comp_(comp)
        {
            sort_and_dedup();
        }

        constexpr flat_map(
            sorted_unique_t,
            key_container_type key_cont,
            mapped_container_type mapped_cont,
            const compare& comp = compare()
        )
            : c_(std::move(key_cont), std::move(mapped_cont))
            , comp_(comp)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr flat_map(input_it first, input_it last, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(first, last);
        }

        constexpr flat_map(initializer_list<value_type> il, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(il.begin(), il.end());
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(addressof(c_.keys), addressof(c_.values), 0u);
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), 0u);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(addressof(c_.keys), addressof(c_.values), c_.keys.size());
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), c_.keys.size());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return c_.keys.empty();
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return c_.keys.size();
        }

        [[nodiscard]] constexpr const key_container_type& keys() const noexcept
        {
            return c_.keys;
        }

        [[nodiscard]] constexpr const mapped_container_type& values() const noexcept
        {
            return c_.values;
        }

        [[nodiscard]] constexpr containers extract() &&
        {
            containers out = std::move(c_);
            c_.keys.clear();
            c_.values.clear();
            return out;
        }

        constexpr void replace(key_container_type&& key_cont, mapped_container_type&& mapped_cont)
        {
            c_.keys = std::move(key_cont);
            c_.values = std::move(mapped_cont);
        }

        [[nodiscard]] constexpr t& at(const key& k)
        {
            size_type idx = lower_idx(k);
            if (idx >= c_.keys.size() || comp_(k, c_.keys[idx]))
            {
                throw out_of_range("flat_map::at");
            }
            return c_.values[idx];
        }

        [[nodiscard]] constexpr const t& at(const key& k) const
        {
            size_type idx = lower_idx(k);
            if (idx >= c_.keys.size() || comp_(k, c_.keys[idx]))
            {
                throw out_of_range("flat_map::at");
            }
            return c_.values[idx];
        }

        [[nodiscard]] constexpr t& operator[](const key& k)
        {
            return try_emplace(k).first->second;
        }

        [[nodiscard]] constexpr t& operator[](key&& k)
        {
            return try_emplace(std::move(k)).first->second;
        }

        // C++29 P3091R6 lookup
        [[nodiscard]] constexpr optional<t&> lookup(const key& k) noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<t&>();
            }
            return optional<t&>(c_.values[it.idx_]);
        }

        [[nodiscard]] constexpr optional<const t&> lookup(const key& k) const noexcept
        {
            auto it = find(k);
            if (it == end())
            {
                return optional<const t&>();
            }
            return optional<const t&>(c_.values[it.idx_]);
        }

        constexpr void clear() noexcept
        {
            c_.keys.clear();
            c_.values.clear();
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(const key& k, args&&... a)
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return pair<iterator, bool>(
                    iterator(addressof(c_.keys), addressof(c_.values), idx),
                    false
                );
            }
            c_.keys.insert(c_.keys.begin() + static_cast<difference_type>(idx), k);
            try
            {
                c_.values.emplace(
                    c_.values.begin() + static_cast<difference_type>(idx),
                    std::forward<args>(a)...
                );
            }
            catch (...)
            {
                c_.keys.erase(c_.keys.begin() + static_cast<difference_type>(idx));
                throw;
            }
            return pair<iterator, bool>(
                iterator(addressof(c_.keys), addressof(c_.values), idx),
                true
            );
        }

        template <class... args>
        constexpr pair<iterator, bool> try_emplace(key&& k, args&&... a)
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return pair<iterator, bool>(
                    iterator(addressof(c_.keys), addressof(c_.values), idx),
                    false
                );
            }
            c_.keys.insert(c_.keys.begin() + static_cast<difference_type>(idx), std::move(k));
            try
            {
                c_.values.emplace(
                    c_.values.begin() + static_cast<difference_type>(idx),
                    std::forward<args>(a)...
                );
            }
            catch (...)
            {
                c_.keys.erase(c_.keys.begin() + static_cast<difference_type>(idx));
                throw;
            }
            return pair<iterator, bool>(
                iterator(addressof(c_.keys), addressof(c_.values), idx),
                true
            );
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            value_type v(std::forward<args>(a)...);
            return try_emplace(std::move(v.first), std::move(v.second));
        }

        constexpr pair<iterator, bool> insert(const value_type& v)
        {
            return try_emplace(v.first, v.second);
        }

        constexpr pair<iterator, bool> insert(value_type&& v)
        {
            return try_emplace(std::move(v.first), std::move(v.second));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = pos.idx_;
            c_.keys.erase(c_.keys.begin() + static_cast<difference_type>(idx));
            c_.values.erase(c_.values.begin() + static_cast<difference_type>(idx));
            return iterator(addressof(c_.keys), addressof(c_.values), idx);
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr void swap(flat_map& other) noexcept
        {
            std::swap(c_.keys, other.c_.keys);
            std::swap(c_.values, other.c_.values);
            std::swap(comp_, other.comp_);
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return iterator(addressof(c_.keys), addressof(c_.values), idx);
            }
            return end();
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return const_iterator(addressof(c_.keys), addressof(c_.values), idx);
            }
            return end();
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return contains(k) ? 1u : 0u;
        }

        [[nodiscard]] constexpr iterator lower_bound(const key& k)
        {
            return iterator(addressof(c_.keys), addressof(c_.values), lower_idx(k));
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), lower_idx(k));
        }

        [[nodiscard]] constexpr iterator upper_bound(const key& k)
        {
            return iterator(addressof(c_.keys), addressof(c_.values), upper_idx(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), upper_idx(k));
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            return pair<iterator, iterator>(lower_bound(k), upper_bound(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }

    private:
        constexpr void sort_and_dedup()
        {
            size_type n = c_.keys.size();
            for (size_type i = 1u; i < n; ++i)
            {
                key kv = std::move(c_.keys[i]);
                t vv = std::move(c_.values[i]);
                size_type j = i;
                while (j > 0u && comp_(kv, c_.keys[j - 1u]))
                {
                    c_.keys[j] = std::move(c_.keys[j - 1u]);
                    c_.values[j] = std::move(c_.values[j - 1u]);
                    --j;
                }
                c_.keys[j] = std::move(kv);
                c_.values[j] = std::move(vv);
            }
            size_type write = 0u;
            for (size_type i = 0u; i < n; ++i)
            {
                if (write == 0u || comp_(c_.keys[write - 1u], c_.keys[i]))
                {
                    if (write != i)
                    {
                        c_.keys[write] = std::move(c_.keys[i]);
                        c_.values[write] = std::move(c_.values[i]);
                    }
                    ++write;
                }
            }
            while (c_.keys.size() > write)
            {
                c_.keys.pop_back();
                c_.values.pop_back();
            }
        }
    };

    template <class key, class t, class compare, class kc, class mc>
    [[nodiscard]] constexpr bool operator==(
        const flat_map<key, t, compare, kc, mc>& lhs,
        const flat_map<key, t, compare, kc, mc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class kc, class mc>
    [[nodiscard]] constexpr auto operator<=>(
        const flat_map<key, t, compare, kc, mc>& lhs,
        const flat_map<key, t, compare, kc, mc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class kc, class mc>
    constexpr void swap(
        flat_map<key, t, compare, kc, mc>& lhs,
        flat_map<key, t, compare, kc, mc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class compare, class kc, class mc, class pred>
    constexpr typename flat_map<key, t, compare, kc, mc>::size_type erase_if(
        flat_map<key, t, compare, kc, mc>& c,
        pred p
    )
    {
        typename flat_map<key, t, compare, kc, mc>::size_type removed = 0u;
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

    template <
        class key,
        class t,
        class compare = less<key>,
        class key_container = vector<key>,
        class mapped_container = vector<t>>
    class flat_multimap
    {
    public:
        using key_type = key;
        using mapped_type = t;
        using value_type = pair<key_type, mapped_type>;
        using key_compare = compare;
        using key_container_type = key_container;
        using mapped_container_type = mapped_container;
        using size_type = typename key_container::size_type;
        using difference_type = typename key_container::difference_type;
        using reference = pair<const key_type&, mapped_type&>;
        using const_reference = pair<const key_type&, const mapped_type&>;

        struct containers
        {
            key_container_type keys;
            mapped_container_type values;
        };

    private:
        containers c_;
        [[no_unique_address]] compare comp_;

        [[nodiscard]] constexpr size_type lower_idx(const key& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.keys.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(c_.keys[mid], x))
                {
                    lo = mid + 1u;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }

        [[nodiscard]] constexpr size_type upper_idx(const key& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.keys.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(x, c_.keys[mid]))
                {
                    hi = mid;
                }
                else
                {
                    lo = mid + 1u;
                }
            }
            return lo;
        }

    public:
        using iterator = typename flat_map<key, t, compare, key_container, mapped_container>::iterator;
        using const_iterator =
            typename flat_map<key, t, compare, key_container, mapped_container>::const_iterator;

        constexpr flat_multimap() = default;

        constexpr explicit flat_multimap(const compare& comp)
            : c_()
            , comp_(comp)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr flat_multimap(input_it first, input_it last, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(first, last);
        }

        constexpr flat_multimap(
            initializer_list<value_type> il,
            const compare& comp = compare()
        )
            : c_()
            , comp_(comp)
        {
            insert(il.begin(), il.end());
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return c_.keys.empty();
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return c_.keys.size();
        }

        [[nodiscard]] constexpr const key_container_type& keys() const noexcept
        {
            return c_.keys;
        }

        [[nodiscard]] constexpr const mapped_container_type& values() const noexcept
        {
            return c_.values;
        }

        [[nodiscard]] constexpr containers extract() &&
        {
            containers out = std::move(c_);
            c_.keys.clear();
            c_.values.clear();
            return out;
        }

        constexpr void replace(key_container_type&& key_cont, mapped_container_type&& mapped_cont)
        {
            c_.keys = std::move(key_cont);
            c_.values = std::move(mapped_cont);
        }

        constexpr void clear() noexcept
        {
            c_.keys.clear();
            c_.values.clear();
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            value_type v(std::forward<args>(a)...);
            size_type idx = upper_idx(v.first);
            c_.keys.insert(c_.keys.begin() + static_cast<difference_type>(idx), std::move(v.first));
            c_.values.insert(
                c_.values.begin() + static_cast<difference_type>(idx),
                std::move(v.second)
            );
            return iterator(addressof(c_.keys), addressof(c_.values), idx);
        }

        constexpr iterator insert(const value_type& v)
        {
            return emplace(v);
        }

        constexpr iterator insert(value_type&& v)
        {
            return emplace(std::move(v));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                emplace(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        constexpr iterator erase(const_iterator pos)
        {
            size_type idx = static_cast<size_type>(pos - begin());
            c_.keys.erase(c_.keys.begin() + static_cast<difference_type>(idx));
            c_.values.erase(c_.values.begin() + static_cast<difference_type>(idx));
            return iterator(addressof(c_.keys), addressof(c_.values), idx);
        }

        constexpr size_type erase(const key& k)
        {
            size_type lo = lower_idx(k);
            size_type hi = upper_idx(k);
            if (lo < hi)
            {
                c_.keys.erase(
                    c_.keys.begin() + static_cast<difference_type>(lo),
                    c_.keys.begin() + static_cast<difference_type>(hi)
                );
                c_.values.erase(
                    c_.values.begin() + static_cast<difference_type>(lo),
                    c_.values.begin() + static_cast<difference_type>(hi)
                );
            }
            return hi - lo;
        }

        constexpr void swap(flat_multimap& other) noexcept
        {
            std::swap(c_.keys, other.c_.keys);
            std::swap(c_.values, other.c_.values);
            std::swap(comp_, other.comp_);
        }

        [[nodiscard]] constexpr iterator begin() noexcept
        {
            return iterator(addressof(c_.keys), addressof(c_.values), 0u);
        }

        [[nodiscard]] constexpr iterator end() noexcept
        {
            return iterator(addressof(c_.keys), addressof(c_.values), c_.keys.size());
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), 0u);
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), c_.keys.size());
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return begin();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return end();
        }

        [[nodiscard]] constexpr iterator find(const key& k)
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return iterator(addressof(c_.keys), addressof(c_.values), idx);
            }
            return end();
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            size_type idx = lower_idx(k);
            if (idx < c_.keys.size() && !comp_(k, c_.keys[idx]))
            {
                return const_iterator(addressof(c_.keys), addressof(c_.values), idx);
            }
            return end();
        }

        [[nodiscard]] constexpr iterator lower_bound(const key& k)
        {
            return iterator(addressof(c_.keys), addressof(c_.values), lower_idx(k));
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), lower_idx(k));
        }

        [[nodiscard]] constexpr iterator upper_bound(const key& k)
        {
            return iterator(addressof(c_.keys), addressof(c_.values), upper_idx(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return const_iterator(addressof(c_.keys), addressof(c_.values), upper_idx(k));
        }

        [[nodiscard]] constexpr pair<iterator, iterator> equal_range(const key& k)
        {
            return pair<iterator, iterator>(lower_bound(k), upper_bound(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return upper_idx(k) - lower_idx(k);
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return count(k) != 0u;
        }
    };

    template <class key, class t, class compare, class kc, class mc>
    [[nodiscard]] constexpr bool operator==(
        const flat_multimap<key, t, compare, kc, mc>& lhs,
        const flat_multimap<key, t, compare, kc, mc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class kc, class mc>
    [[nodiscard]] constexpr auto operator<=>(
        const flat_multimap<key, t, compare, kc, mc>& lhs,
        const flat_multimap<key, t, compare, kc, mc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class t, class compare, class kc, class mc>
    constexpr void swap(
        flat_multimap<key, t, compare, kc, mc>& lhs,
        flat_multimap<key, t, compare, kc, mc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class t, class compare, class kc, class mc, class pred>
    constexpr typename flat_multimap<key, t, compare, kc, mc>::size_type erase_if(
        flat_multimap<key, t, compare, kc, mc>& c,
        pred p
    )
    {
        typename flat_multimap<key, t, compare, kc, mc>::size_type removed = 0u;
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

    template <class key, class compare = less<key>, class key_container = vector<key>>
    class flat_set
    {
    public:
        using key_type = key;
        using value_type = key;
        using key_compare = compare;
        using value_compare = compare;
        using container_type = key_container;
        using size_type = typename key_container::size_type;
        using difference_type = typename key_container::difference_type;
        using reference = const value_type&;
        using const_reference = const value_type&;
        using iterator = typename key_container::const_iterator;
        using const_iterator = typename key_container::const_iterator;
        using reverse_iterator = std::reverse_iterator<iterator>;
        using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    private:
        key_container c_;
        [[no_unique_address]] compare comp_;

        template <class k>
        [[nodiscard]] constexpr size_type lower_idx(const k& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(c_[mid], x))
                {
                    lo = mid + 1u;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }

        template <class k>
        [[nodiscard]] constexpr size_type upper_idx(const k& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(x, c_[mid]))
                {
                    hi = mid;
                }
                else
                {
                    lo = mid + 1u;
                }
            }
            return lo;
        }

    public:
        constexpr flat_set() = default;

        constexpr explicit flat_set(const compare& comp)
            : c_()
            , comp_(comp)
        {
        }

        constexpr flat_set(sorted_unique_t, key_container cont, const compare& comp = compare())
            : c_(std::move(cont))
            , comp_(comp)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr flat_set(input_it first, input_it last, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(first, last);
        }

        constexpr flat_set(initializer_list<value_type> il, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(il.begin(), il.end());
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return c_.cbegin();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return c_.cend();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return c_.cbegin();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return c_.cend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return c_.empty();
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return c_.size();
        }

        [[nodiscard]] constexpr key_container extract() &&
        {
            key_container out = std::move(c_);
            c_.clear();
            return out;
        }

        constexpr void replace(key_container&& cont)
        {
            c_ = std::move(cont);
        }

        constexpr void clear() noexcept
        {
            c_.clear();
        }

        constexpr pair<iterator, bool> insert(const value_type& v)
        {
            size_type idx = lower_idx(v);
            if (idx < c_.size() && !comp_(v, c_[idx]))
            {
                return pair<iterator, bool>(c_.cbegin() + static_cast<difference_type>(idx), false);
            }
            c_.insert(c_.cbegin() + static_cast<difference_type>(idx), v);
            return pair<iterator, bool>(c_.cbegin() + static_cast<difference_type>(idx), true);
        }

        constexpr pair<iterator, bool> insert(value_type&& v)
        {
            size_type idx = lower_idx(v);
            if (idx < c_.size() && !comp_(v, c_[idx]))
            {
                return pair<iterator, bool>(c_.cbegin() + static_cast<difference_type>(idx), false);
            }
            c_.insert(c_.cbegin() + static_cast<difference_type>(idx), std::move(v));
            return pair<iterator, bool>(c_.cbegin() + static_cast<difference_type>(idx), true);
        }

        template <class... args>
        constexpr pair<iterator, bool> emplace(args&&... a)
        {
            value_type v(std::forward<args>(a)...);
            return insert(std::move(v));
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                insert(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        constexpr iterator erase(const_iterator pos)
        {
            return c_.erase(pos);
        }

        constexpr size_type erase(const key& k)
        {
            auto it = find(k);
            if (it == end())
            {
                return 0u;
            }
            erase(it);
            return 1u;
        }

        constexpr void swap(flat_set& other) noexcept
        {
            std::swap(c_, other.c_);
            std::swap(comp_, other.comp_);
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            size_type idx = lower_idx(k);
            if (idx < c_.size() && !comp_(k, c_[idx]))
            {
                return c_.cbegin() + static_cast<difference_type>(idx);
            }
            return end();
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return contains(k) ? 1u : 0u;
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return c_.cbegin() + static_cast<difference_type>(lower_idx(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return c_.cbegin() + static_cast<difference_type>(upper_idx(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }
    };

    template <class key, class compare, class kc>
    [[nodiscard]] constexpr bool operator==(
        const flat_set<key, compare, kc>& lhs,
        const flat_set<key, compare, kc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class kc>
    [[nodiscard]] constexpr auto operator<=>(
        const flat_set<key, compare, kc>& lhs,
        const flat_set<key, compare, kc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class kc>
    constexpr void swap(
        flat_set<key, compare, kc>& lhs,
        flat_set<key, compare, kc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class compare, class kc, class pred>
    constexpr typename flat_set<key, compare, kc>::size_type erase_if(
        flat_set<key, compare, kc>& c,
        pred p
    )
    {
        typename flat_set<key, compare, kc>::size_type removed = 0u;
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

    template <class key, class compare = less<key>, class key_container = vector<key>>
    class flat_multiset
    {
    public:
        using key_type = key;
        using value_type = key;
        using key_compare = compare;
        using value_compare = compare;
        using container_type = key_container;
        using size_type = typename key_container::size_type;
        using difference_type = typename key_container::difference_type;
        using const_iterator = typename key_container::const_iterator;
        using iterator = const_iterator;

    private:
        key_container c_;
        [[no_unique_address]] compare comp_;

        [[nodiscard]] constexpr size_type lower_idx(const key& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(c_[mid], x))
                {
                    lo = mid + 1u;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }

        [[nodiscard]] constexpr size_type upper_idx(const key& x) const noexcept
        {
            size_type lo = 0u;
            size_type hi = c_.size();
            while (lo < hi)
            {
                size_type mid = lo + (hi - lo) / 2u;
                if (comp_(x, c_[mid]))
                {
                    hi = mid;
                }
                else
                {
                    lo = mid + 1u;
                }
            }
            return lo;
        }

    public:
        constexpr flat_multiset() = default;

        constexpr explicit flat_multiset(const compare& comp)
            : c_()
            , comp_(comp)
        {
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr flat_multiset(input_it first, input_it last, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(first, last);
        }

        constexpr flat_multiset(initializer_list<value_type> il, const compare& comp = compare())
            : c_()
            , comp_(comp)
        {
            insert(il.begin(), il.end());
        }

        [[nodiscard]] constexpr const_iterator begin() const noexcept
        {
            return c_.cbegin();
        }

        [[nodiscard]] constexpr const_iterator end() const noexcept
        {
            return c_.cend();
        }

        [[nodiscard]] constexpr const_iterator cbegin() const noexcept
        {
            return c_.cbegin();
        }

        [[nodiscard]] constexpr const_iterator cend() const noexcept
        {
            return c_.cend();
        }

        [[nodiscard]] constexpr bool empty() const noexcept
        {
            return c_.empty();
        }

        [[nodiscard]] constexpr size_type size() const noexcept
        {
            return c_.size();
        }

        [[nodiscard]] constexpr key_container extract() &&
        {
            key_container out = std::move(c_);
            c_.clear();
            return out;
        }

        constexpr void replace(key_container&& cont)
        {
            c_ = std::move(cont);
        }

        constexpr void clear() noexcept
        {
            c_.clear();
        }

        constexpr iterator insert(const value_type& v)
        {
            size_type idx = upper_idx(v);
            c_.insert(c_.cbegin() + static_cast<difference_type>(idx), v);
            return c_.cbegin() + static_cast<difference_type>(idx);
        }

        template <class... args>
        constexpr iterator emplace(args&&... a)
        {
            value_type v(std::forward<args>(a)...);
            return insert(v);
        }

        template <class input_it>
            requires input_iterator<input_it>
        constexpr void insert(input_it first, input_it last)
        {
            for (; first != last; ++first)
            {
                insert(*first);
            }
        }

        constexpr void insert(initializer_list<value_type> il)
        {
            insert(il.begin(), il.end());
        }

        constexpr iterator erase(const_iterator pos)
        {
            return c_.erase(pos);
        }

        constexpr size_type erase(const key& k)
        {
            size_type lo = lower_idx(k);
            size_type hi = upper_idx(k);
            if (lo < hi)
            {
                c_.erase(
                    c_.cbegin() + static_cast<difference_type>(lo),
                    c_.cbegin() + static_cast<difference_type>(hi)
                );
            }
            return hi - lo;
        }

        constexpr void swap(flat_multiset& other) noexcept
        {
            std::swap(c_, other.c_);
            std::swap(comp_, other.comp_);
        }

        [[nodiscard]] constexpr const_iterator find(const key& k) const
        {
            size_type idx = lower_idx(k);
            if (idx < c_.size() && !comp_(k, c_[idx]))
            {
                return c_.cbegin() + static_cast<difference_type>(idx);
            }
            return end();
        }

        [[nodiscard]] constexpr bool contains(const key& k) const
        {
            return find(k) != end();
        }

        [[nodiscard]] constexpr size_type count(const key& k) const
        {
            return upper_idx(k) - lower_idx(k);
        }

        [[nodiscard]] constexpr const_iterator lower_bound(const key& k) const
        {
            return c_.cbegin() + static_cast<difference_type>(lower_idx(k));
        }

        [[nodiscard]] constexpr const_iterator upper_bound(const key& k) const
        {
            return c_.cbegin() + static_cast<difference_type>(upper_idx(k));
        }

        [[nodiscard]] constexpr pair<const_iterator, const_iterator> equal_range(
            const key& k
        ) const
        {
            return pair<const_iterator, const_iterator>(lower_bound(k), upper_bound(k));
        }
    };

    template <class key, class compare, class kc>
    [[nodiscard]] constexpr bool operator==(
        const flat_multiset<key, compare, kc>& lhs,
        const flat_multiset<key, compare, kc>& rhs
    )
    {
        return lhs.size() == rhs.size()
               && luna::assoc_detail::assoc_equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class kc>
    [[nodiscard]] constexpr auto operator<=>(
        const flat_multiset<key, compare, kc>& lhs,
        const flat_multiset<key, compare, kc>& rhs
    )
    {
        return luna::assoc_detail::assoc_cmp_3way(lhs.begin(), lhs.end(), rhs.begin(), rhs.end());
    }

    template <class key, class compare, class kc>
    constexpr void swap(
        flat_multiset<key, compare, kc>& lhs,
        flat_multiset<key, compare, kc>& rhs
    ) noexcept(noexcept(lhs.swap(rhs)))
    {
        lhs.swap(rhs);
    }

    template <class key, class compare, class kc, class pred>
    constexpr typename flat_multiset<key, compare, kc>::size_type erase_if(
        flat_multiset<key, compare, kc>& c,
        pred p
    )
    {
        typename flat_multiset<key, compare, kc>::size_type removed = 0u;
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

    namespace pmr
    {
        template <class key, class t, class compare = less<key>>
        using map = std::map<key, t, compare, polymorphic_allocator<pair<const key, t>>>;

        template <class key, class t, class compare = less<key>>
        using multimap = std::multimap<key, t, compare, polymorphic_allocator<pair<const key, t>>>;

        template <class key, class compare = less<key>>
        using set = std::set<key, compare, polymorphic_allocator<key>>;

        template <class key, class compare = less<key>>
        using multiset = std::multiset<key, compare, polymorphic_allocator<key>>;

        template <class key, class t, class hash = std::hash<key>, class eq = equal_to<key>>
        using unordered_map = std::unordered_map<
            key,
            t,
            hash,
            eq,
            polymorphic_allocator<pair<const key, t>>>;

        template <class key, class t, class hash = std::hash<key>, class eq = equal_to<key>>
        using unordered_multimap = std::unordered_multimap<
            key,
            t,
            hash,
            eq,
            polymorphic_allocator<pair<const key, t>>>;

        template <class key, class hash = std::hash<key>, class eq = equal_to<key>>
        using unordered_set = std::unordered_set<key, hash, eq, polymorphic_allocator<key>>;

        template <class key, class hash = std::hash<key>, class eq = equal_to<key>>
        using unordered_multiset = std::unordered_multiset<key, hash, eq, polymorphic_allocator<key>>;
    }
}
