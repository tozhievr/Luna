/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.scalar;

export namespace luna
{
    namespace view_detail
    {
        template <class array>
        struct length;

        template <class t, std::size_t n>
        struct length<t[n]>
        {
            static constexpr std::size_t value = n;
        };
    }

    // Borrow only complete arrays. No constructor from an address and a user-supplied length.
    template <class t>
    class slice
    {
        t* first_;
        std::size_t size_;

    public:
        constexpr slice() noexcept : first_(nullptr), size_(0) {}

        template <class array>
        constexpr auto bind(array& source) noexcept -> void
        {
            first_ = source;
            size_ = view_detail::length<array>::value;
        }

        template <class element>
        constexpr auto prefix(slice<element> source, std::size_t count) noexcept -> void
        {
            if (count > source.size()) __builtin_trap();
            if (count) first_ = &source[0];
            size_ = count;
        }

        [[nodiscard]] constexpr auto size() const noexcept -> std::size_t { return size_; }
        [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size_ == 0; }

        [[nodiscard]] constexpr auto operator[](std::size_t index) const noexcept -> t&
        {
            if (index >= size_) __builtin_trap();
            return first_[index];
        }

        [[nodiscard]] constexpr auto sub(std::size_t start, std::size_t count) const noexcept -> slice
        {
            if (start > size_ || count > size_ - start) __builtin_trap();
            slice result{};
            if (count) result.first_ = first_ + start;
            result.size_ = count;
            return result;
        }
    };

    using Text = slice<const char>;
    using Buffer = slice<char>;

    template <class array>
    [[nodiscard]] constexpr auto text(const array& source) noexcept -> Text
    {
        Text result{};
        result.bind(source);
        auto n = result.size();
        if (n && !result[n - 1]) --n;
        return result.sub(0, n);
    }

    template <class array>
    [[nodiscard]] constexpr auto buffer(array& source) noexcept -> Buffer
    {
        Buffer result{};
        result.bind(source);
        return result;
    }

    [[nodiscard]] constexpr auto written(Buffer bytes, std::size_t count) noexcept -> Text
    {
        // A view of the initialized prefix only.
        Text result{};
        result.prefix(bytes, count);
        return result;
    }

    [[nodiscard]] constexpr auto content(Buffer bytes) noexcept -> Text
    {
        std::size_t n = 0;
        while (n < bytes.size() && bytes[n]) ++n;
        return written(bytes, n);
    }
}
