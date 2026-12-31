/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace std
{
    using uint8_t    = unsigned char;
    using uint16_t   = unsigned short;
    using uint32_t   = unsigned int;
    using uint64_t   = unsigned long long;
    using int8_t     = signed char;
    using int16_t    = signed short;
    using int32_t    = signed int;
    using int64_t    = signed long long;
    using size_t     = decltype(sizeof(0));
    using ptrdiff_t  = decltype(static_cast<int*>(nullptr) - static_cast<int*>(nullptr));
    using nullptr_t  = decltype(nullptr);
    using byte       = unsigned char;
    using float32_t  = float;
    using float64_t  = double;
    using float128_t = long double;
} // namespace std

export namespace luna
{
    using uint8_t = std::uint8_t;
    using uint16_t = std::uint16_t;
    using uint32_t = std::uint32_t;
    using uint64_t = std::uint64_t;
    using int8_t = std::int8_t;
    using int16_t = std::int16_t;
    using int32_t = std::int32_t;
    using int64_t = std::int64_t;
    using size_t = std::size_t;
    using ptrdiff_t = std::ptrdiff_t;
    using nullptr_t = std::nullptr_t;
    using byte = std::byte;
    using float32_t = std::float32_t;
    using float64_t = std::float64_t;
    using float128_t = std::float128_t;
}
