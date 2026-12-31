// Target-independent identities, canonical types and integer values.
export module light.sema.types;
import std;
import light.ast.types;
import light.npabi;

export namespace light::sema
{
    using ast::NodeId;
    enum class Status : std::uint8_t
    {
        Valid,
        Invalid,
        Pending,
        Unsupported,
        Limit,
        Conflict
    };
    enum class Error : std::uint8_t
    {
        None,
        Type,
        Conversion,
        NotModifiable,
        Ambiguous,
        NoCandidate,
        Deleted,
        Overflow,
        DivisionByZero,
        Shift,
        Uninitialized,
        Bounds,
        Lifetime,
        InvalidPointer,
        Leak,
        InvalidBytecode,
        NonConstant,
        Uncaught,
        Budget,
        Cancelled,
        Substitution,
        Cycle,
        Missing,
        Conflict,
        Unsupported
    };

    struct DiagSpan
    {
        std::uint64_t   file   = 0;
        ast::ByteOffset begin  = 0;
        ast::ByteOffset length = 0;

        [[nodiscard]] constexpr bool valid() const noexcept
        {
            return file != 0;
        }

        friend constexpr bool operator==(DiagSpan, DiagSpan) = default;
    };

    struct DiagTraceEntry
    {
        DiagSpan    span{};
        std::string message;
    };

    class Failure final : public std::runtime_error
    {
        Error                       code_;
        std::uint32_t               diag_code_ = 0;
        DiagSpan                    span_{};
        std::vector<DiagTraceEntry> trace_;

      public:

        explicit Failure(
            Error         c,
            char const*   why,
            std::uint32_t diag_code = 0,
            DiagSpan      span      = {}
        )
            : std::runtime_error(why ? why : "")
            , code_(c)
            , diag_code_(diag_code)
            , span_(span)
        {}

        explicit Failure(
            Error              c,
            std::string const& why,
            std::uint32_t      diag_code = 0,
            DiagSpan           span      = {}
        )
            : std::runtime_error(why)
            , code_(c)
            , diag_code_(diag_code)
            , span_(span)
        {}

        [[nodiscard]] Error code() const noexcept
        {
            return code_;
        }

        [[nodiscard]] std::uint32_t diag_code() const noexcept
        {
            return diag_code_;
        }

        [[nodiscard]] DiagSpan const& span() const noexcept
        {
            return span_;
        }

        [[nodiscard]] std::vector<DiagTraceEntry> const& trace() const noexcept
        {
            return trace_;
        }

        void attach_span(DiagSpan s) noexcept
        {
            if (!span_.valid() && s.valid())
            {
                span_ = s;
            }
        }

        void push_trace(DiagTraceEntry entry)
        {
            trace_.push_back(std::move(entry));
        }
    };

    [[noreturn]] inline void fail(Error e, char const* why)
    {
        throw Failure(e, why);
    }

    [[noreturn]] inline void fail_diag(
        Error              e,
        std::uint32_t      diag_code,
        std::string const& why,
        DiagSpan           span = {}
    )
    {
        throw Failure(e, why, diag_code, span);
    }

    struct IntFormat
    {
        std::uint8_t width   = 32;
        bool         sign    = true;
        bool         boolean = false;

        constexpr bool valid() const noexcept
        {
            return width >= 1 && width <= 64
                   && (!boolean || (width == 1 && !sign));
        }

        friend constexpr auto operator<=>(IntFormat, IntFormat) = default;
    };

    constexpr std::uint64_t mask(unsigned n) noexcept
    {
        return n >= 64 ? ~std::uint64_t{} : (std::uint64_t{1} << n) - 1;
    }

    // Canonical two's-complement bits. No host signed overflow, no host ABI
    // assumptions.
    struct Integer
    {
        IntFormat     format{};
        std::uint64_t bits = 0;

        constexpr bool valid() const noexcept
        {
            return format.valid() && (bits & ~mask(format.width)) == 0;
        }

        static constexpr Integer make(IntFormat f, std::uint64_t b)
        {
            if (!f.valid())
            {
                throw std::invalid_argument("invalid integer format");
            }
            return {f, b & mask(f.width)};
        }

        static constexpr Integer truth(bool v)
        {
            return {{1, false, true}, v ? 1u : 0u};
        }

        constexpr bool negative() const noexcept
        {
            return format.sign && format.width && format.width <= 64
                   && ((bits >> (format.width - 1)) & 1u);
        }

        constexpr std::uint64_t magnitude() const noexcept
        {
            return negative() ? ((~bits + 1) & mask(format.width)) : bits;
        }

        constexpr bool truth() const noexcept
        {
            return bits != 0;
        }

        constexpr std::uint64_t extended() const noexcept
        {
            return negative() ? bits | ~mask(format.width) : bits;
        }

        constexpr Integer cast(IntFormat f) const
        {
            if (!valid())
            {
                throw std::invalid_argument("invalid integer");
            }
            return f.boolean ? truth(bits != 0) : make(f, extended());
        }

        friend constexpr auto operator<=>(Integer, Integer) = default;
    };

    // Finite IEEE-754 binary32/binary64 values. Bitwise ordering is for cache
    // keys only; arithmetic and numeric comparisons use the decoded value.
    struct Floating
    {
        std::uint8_t  width = 64;
        std::uint64_t bits  = 0;

        constexpr unsigned fraction() const noexcept
        {
            return width == 32 ? 23 : 52;
        }

        constexpr unsigned exponent_bits() const noexcept
        {
            return width == 32 ? 8 : 11;
        }

        constexpr int bias() const noexcept
        {
            return width == 32 ? 127 : 1023;
        }

        constexpr bool valid() const noexcept
        {
            return (width == 32 || width == 64) && !(bits & ~mask(width))
                   && ((bits >> fraction()) & mask(exponent_bits()))
                          != mask(exponent_bits());
        }

        constexpr bool negative() const noexcept
        {
            return (bits >> (width == 32 ? 31 : 63)) & 1;
        }

        constexpr bool truth() const noexcept
        {
            return (bits & mask(width == 32 ? 31 : 63)) != 0;
        }

        friend constexpr auto operator<=>(Floating, Floating) = default;
    };

    namespace fp
    {
        struct Parts
        {
            bool          sign;
            int           exponent;
            std::uint64_t significand;
        };

        inline std::uint64_t jam(std::uint64_t v, unsigned n)
        {
            if (!n)
            {
                return v;
            }
            if (n >= 64)
            {
                return v != 0;
            }
            return (v >> n) | ((v & mask(n)) != 0);
        }

        inline Parts unpack(Floating x)
        {
            if (!x.valid())
            {
                fail(Error::Type, "invalid finite floating value");
            }
            auto f   = x.fraction();
            auto raw = (x.bits >> f) & mask(x.exponent_bits());
            auto m   = x.bits & mask(f);
            int  e   = raw ? int(raw) - x.bias() : 1 - x.bias();
            if (raw)
            {
                m |= std::uint64_t{1} << f;
            }
            else if (m)
            {
                unsigned n = f + 1 - std::bit_width(m);
                m <<= n;
                e -= int(n);
            }
            return {x.negative(), e, m};
        }

        inline Floating pack(
            unsigned      width,
            bool          sign,
            int           e,
            std::uint64_t ext
        )
        {
            if (width != 32 && width != 64)
            {
                fail(Error::Type, "unsupported floating width");
            }
            Floating r{std::uint8_t(width), std::uint64_t(sign) << (width - 1)};
            if (!ext)
            {
                return r;
            }
            auto f   = r.fraction();
            auto top = std::uint64_t{1} << (f + 3);
            if (e < -4096 || e > 4096 || ext >= top * 4)
            {
                fail(Error::Type, "invalid internal floating normalization");
            }
            if (ext >= top * 2)
            {
                ext = jam(ext, 1);
                ++e;
            }
            else
            {
                while (ext < top)
                {
                    ext <<= 1;
                    --e;
                }
            }
            int min = 1 - r.bias();
            if (e < min)
            {
                ext = jam(ext, unsigned(min - e));
                e   = min;
            }
            auto m    = ext >> 3;
            auto tail = ext & 7;
            if (tail > 4 || (tail == 4 && (m & 1)))
            {
                ++m;
            }
            if (m >= (top >> 2))
            {
                m >>= 1;
                ++e;
            }
            if (e > r.bias())
            {
                fail(Error::Overflow, "floating result overflow");
            }
            if (m >= (top >> 3))
            {
                r.bits |= std::uint64_t(e + r.bias()) << f;
            }
            r.bits |= m & mask(f);
            return r;
        }

        inline Floating cast(Floating x, unsigned width)
        {
            auto p = unpack(x);
            if (width != 32 && width != 64)
            {
                fail(Error::Type, "unsupported floating width");
            }
            Floating r{std::uint8_t(width)};
            int      n   = int(r.fraction()) + 3 - int(x.fraction());
            auto     ext = n >= 0 ? p.significand << unsigned(n)
                                  : jam(p.significand, unsigned(-n));
            return pack(width, p.sign, p.exponent, ext);
        }

        inline Floating from_integer(Integer x, unsigned width)
        {
            if (!x.valid())
            {
                fail(Error::Type, "invalid integer operand");
            }
            if (width != 32 && width != 64)
            {
                fail(Error::Type, "unsupported floating width");
            }
            Floating r{std::uint8_t(width)};
            auto     m = x.magnitude();
            if (!m)
            {
                return r;
            }
            int e = int(std::bit_width(m)) - 1;
            int n = int(r.fraction()) + 3 - e;
            return pack(
                width,
                x.negative(),
                e,
                n >= 0 ? m << unsigned(n) : jam(m, unsigned(-n))
            );
        }

        inline Integer to_integer(Floating x, IntFormat f)
        {
            auto p = unpack(x);
            if (!f.valid())
            {
                fail(Error::Type, "invalid integer destination");
            }
            if (f.boolean)
            {
                return Integer::truth(x.truth());
            }
            if (!p.significand || p.exponent < 0)
            {
                return Integer::make(f, 0);
            }
            if (p.exponent >= 64)
            {
                fail(Error::Conversion, "floating to integer out of range");
            }
            int  n   = p.exponent - int(x.fraction());
            auto m   = n >= 0 ? p.significand << unsigned(n)
                              : p.significand >> unsigned(-n);
            auto cap = f.sign ? (std::uint64_t{1} << (f.width - 1)) - (!p.sign)
                              : mask(f.width);
            if (m > cap || (p.sign && !f.sign && m))
            {
                fail(Error::Conversion, "floating to integer out of range");
            }
            return Integer::make(f, p.sign ? 0 - m : m);
        }

        inline int compare(Floating a, Floating b)
        {
            if (!a.valid() || !b.valid() || a.width != b.width)
            {
                fail(Error::Type, "floating comparison requires common format");
            }
            if (!a.truth() && !b.truth())
            {
                return 0;
            }
            if (a.bits == b.bits)
            {
                return 0;
            }
            if (a.negative() != b.negative())
            {
                return a.negative() ? -1 : 1;
            }
            return (a.bits < b.bits) != a.negative() ? -1 : 1;
        }

        inline Floating add(Floating a, Floating b, bool subtract = false)
        {
            auto x = unpack(a), y = unpack(b);
            if (a.width != b.width)
            {
                fail(Error::Type, "floating arithmetic requires common format");
            }
            y.sign ^= subtract;
            if (!x.significand && !y.significand)
            {
                return pack(a.width, x.sign && y.sign, 0, 0);
            }
            if (!x.significand)
            {
                return pack(a.width, y.sign, y.exponent, y.significand << 3);
            }
            if (!y.significand)
            {
                return a;
            }
            if (std::tie(x.exponent, x.significand)
                < std::tie(y.exponent, y.significand))
            {
                std::swap(x, y);
            }
            auto u = x.significand << 3,
                 v = jam(y.significand << 3, unsigned(x.exponent - y.exponent));
            if (x.sign == y.sign)
            {
                return pack(a.width, x.sign, x.exponent, u + v);
            }
            return pack(a.width, u == v ? false : x.sign, x.exponent, u - v);
        }

        // Portable exact 106-bit product, no compiler-specific 128-bit type.
        inline Floating multiply(Floating a, Floating b)
        {
            auto x = unpack(a), y = unpack(b);
            if (a.width != b.width)
            {
                fail(Error::Type, "floating arithmetic requires common format");
            }
            if (!x.significand || !y.significand)
            {
                return pack(a.width, x.sign != y.sign, 0, 0);
            }
            std::uint64_t hi = 0, lo = 0;
            for (unsigned i = 0; y.significand; ++i, y.significand >>= 1)
            {
                if (y.significand & 1)
                {
                    auto v   = x.significand << i;
                    auto old = lo;
                    lo += v;
                    hi += (i ? x.significand >> (64 - i) : 0) + (lo < old);
                }
            }
            auto f   = a.fraction();
            auto n   = f - 3;
            auto ext = (hi << (64 - n)) | (lo >> n) | ((lo & mask(n)) != 0);
            return pack(
                a.width,
                x.sign != y.sign,
                x.exponent + y.exponent,
                ext
            );
        }

        inline Floating divide(Floating a, Floating b)
        {
            auto x = unpack(a), y = unpack(b);
            if (a.width != b.width)
            {
                fail(Error::Type, "floating arithmetic requires common format");
            }
            if (!y.significand)
            {
                fail(Error::DivisionByZero, "zero floating divisor");
            }
            if (!x.significand)
            {
                return pack(a.width, x.sign != y.sign, 0, 0);
            }
            auto r = x.significand;
            int  e = x.exponent - y.exponent;
            if (r < y.significand)
            {
                r <<= 1;
                --e;
            }
            std::uint64_t q = 0;
            for (unsigned i = 0; i < a.fraction() + 4; ++i)
            {
                q <<= 1;
                if (r >= y.significand)
                {
                    ++q;
                    r -= y.significand;
                }
                r <<= 1;
            }
            if (r)
            {
                q |= 1;
            }
            return pack(a.width, x.sign != y.sign, e, q);
        }
    }  // namespace fp
    enum class Builtin : std::uint8_t
    {
        Void,
        Bool,
        Char,
        SChar,
        UChar,
        Char8,
        Char16,
        Char32,
        WChar,
        Short,
        UShort,
        Int,
        UInt,
        Long,
        ULong,
        LongLong,
        ULongLong,
        Float,
        Double,
        LongDouble,
        Nullptr,
        Count
    };
    enum class TypeKind : std::uint8_t
    {
        Builtin,
        Pointer,
        LReference,
        RReference,
        Array,
        Function,
        Record,
        Enum,
        Dependent,
        MemberPointer,
        MetaInfo
    };
    enum class CV : std::uint8_t
    {
        None          = 0,
        Const         = 1,
        Volatile      = 2,
        ConstVolatile = 3
    };

    constexpr bool contains(CV a, CV b) noexcept
    {
        return (unsigned(a) & unsigned(b)) == unsigned(b);
    }

    constexpr CV merge(CV a, CV b) noexcept
    {
        return CV(unsigned(a) | unsigned(b));
    }

    struct TypeId
    {
        std::uint64_t owner = 0;
        std::uint32_t slot  = 0;

        explicit constexpr operator bool() const noexcept
        {
            return owner && slot;
        }

        friend constexpr auto operator<=>(TypeId, TypeId) = default;
    };

    struct Type
    {
        TypeKind            kind    = TypeKind::Builtin;
        CV                  cv      = CV::None;
        Builtin             builtin = Builtin::Void;
        TypeId              element{};
        std::uint64_t       extent = 0;
        NodeId              entity{};
        std::vector<TypeId> parameters;
        bool        variadic = false, noexcept_ = false, scoped_enum = false;
        bool msabi = false;
        friend auto operator<=>(Type const&, Type const&) = default;
    };

    struct Target
    {
        std::uint8_t char_bits = 8, short_bits = 16, int_bits = 32,
                     long_bits = 64, long_long_bits = 64, pointer_bits = 64,
                     wchar_bits  = 32;
        bool         char_signed = true, wchar_signed = true;
        // Explicit target ABI layout in bytes, independent of host ABI.
        std::uint8_t  short_align = 2, int_align = 4, long_align = 8,
                      long_long_align = 8, pointer_align = 8, wchar_align = 4;
        std::uint8_t  float_size = 4, float_align = 4, double_size = 8,
                      double_align = 8, long_double_size = 16,
                      long_double_align = 16;
        std::uint32_t max_explicit_alignment =
            4096;  // target policy, independent of host ABI
        friend constexpr auto operator<=>(Target, Target) = default;

        static constexpr Target lp64()
        {
            return {};
        }

        static constexpr Target llp64()
        {
            Target t;
            t.long_bits        = 32;
            t.wchar_bits       = 32;
            t.wchar_signed     = false;
            t.long_align       = 4;
            t.wchar_align      = 4;
            t.long_double_size = t.long_double_align = 8;
            return t;
        }

        static constexpr Target ilp32()
        {
            Target t;
            t.long_bits    = 32;
            t.pointer_bits = 32;
            t.long_align = t.pointer_align = t.long_long_align =
                t.double_align = t.long_double_align = 4;
            t.long_double_size                       = 12;
            return t;
        }

        constexpr bool valid() const noexcept
        {
            auto aligned = [](unsigned size, unsigned align)
            {
                return size && align && std::has_single_bit(align)
                       && size % align == 0;
            };
            return std::has_single_bit(max_explicit_alignment)
                   && max_explicit_alignment >= std::max(
                          {short_align,
                           int_align,
                           long_align,
                           long_long_align,
                           pointer_align,
                           wchar_align,
                           float_align,
                           double_align,
                           long_double_align}
                      )
                   && aligned(short_bits / 8, short_align)
                   && aligned(int_bits / 8, int_align)
                   && aligned(long_bits / 8, long_align)
                   && aligned(long_long_bits / 8, long_long_align)
                   && aligned(pointer_bits / 8, pointer_align)
                   && aligned(wchar_bits / 8, wchar_align)
                   && aligned(float_size, float_align)
                   && aligned(double_size, double_align)
                   && aligned(long_double_size, long_double_align)
                   && short_bits % 8 == 0 && int_bits % 8 == 0
                   && long_bits % 8 == 0 && char_bits == 8 && short_bits >= 16
                   && short_bits <= int_bits && int_bits >= 16
                   && int_bits <= long_bits && long_bits <= long_long_bits
                   && long_long_bits == 64
                   && (pointer_bits == 32 || pointer_bits == 64)
                   && (wchar_bits == 16 || wchar_bits == 32);
        }
    };

    struct IntegerType
    {
        IntFormat format;
        unsigned  rank;
        Builtin   unsigned_peer;
    };

    inline std::optional<IntegerType> integer_type(Builtin b, Target t)
    {
        using B = Builtin;
        auto v  = [](unsigned w, bool s, unsigned r, B u)
        {
            return IntegerType{{std::uint8_t(w), s, false}, r, u};
        };
        switch (b)
        {
            case B::Bool:
                return IntegerType{{1, false, true}, 0, B::Bool};
            case B::Char:
                return v(8, t.char_signed, 1, B::UChar);
            case B::SChar:
                return v(8, true, 1, B::UChar);
            case B::UChar:
            case B::Char8:
                return v(8, false, 1, B::UChar);
            case B::Short:
                return v(t.short_bits, true, 2, B::UShort);
            case B::UShort:
                return v(t.short_bits, false, 2, B::UShort);
            case B::Int:
                return v(t.int_bits, true, 3, B::UInt);
            case B::UInt:
                return v(t.int_bits, false, 3, B::UInt);
            case B::Long:
                return v(t.long_bits, true, 4, B::ULong);
            case B::ULong:
                return v(t.long_bits, false, 4, B::ULong);
            case B::LongLong:
                return v(64, true, 5, B::ULongLong);
            case B::ULongLong:
                return v(64, false, 5, B::ULongLong);
            case B::Char16:
                return v(16, false, 2, B::UShort);
            case B::Char32:
                return v(32, false, 3, B::UInt);
            case B::WChar:
                return v(
                    t.wchar_bits,
                    t.wchar_signed,
                    t.wchar_bits <= t.short_bits ? 2 : 3,
                    t.wchar_bits <= t.short_bits ? B::UShort : B::UInt
                );
            default:
                return {};
        }
    }

    struct Layout
    {
        std::uint64_t size = 0, alignment = 0;
        friend auto   operator<=>(Layout, Layout) = default;
    };
    enum class Access : std::uint8_t
    {
        Public,
        Protected,
        Private
    };

    struct RecordMember
    {
        std::string   name;
        TypeId        type;
        NodeId        syntax;
        Access        access             = Access::Public;
        std::uint64_t offset             = 0;
        std::uint64_t explicit_alignment = 0;
        bool          no_unique_address  = false;
        bool          is_bitfield        = false;
        std::uint64_t bit_width          = 0;
        bool          is_mutable         = false;
    };

    struct RecordBase
    {
        TypeId        type;
        NodeId        syntax;
        Access        access     = Access::Public;
        std::uint64_t offset     = 0;
        bool          is_virtual = false;
    };

    struct RecordTraits
    {
        bool user_constructor = false, user_destructor = false,
             default_member_initializer = false, polymorphic = false,
             packed = false;
    };

    struct RecordDefinition
    {
        bool                      is_union = false;
        std::vector<RecordMember> members;
        Layout                    layout;
        bool                      trivial_default = true;
        std::vector<RecordBase>   bases;
        std::uint64_t             data_size = 0;
        bool                      aggregate = true;
        RecordTraits              traits{};
        bool                      abi_known = true;
        // Unique virtual bases in initialization order (dependencies first).
        // This is a semantic plan, not physical target offsets.
        std::vector<TypeId> virtual_bases;
        // NPABI physical layout (RFC-NPABI-0001 section 8.2). nvsize/nvalign
        // describe the non-virtual part used when this record is a base
        // subobject.
        std::uint64_t nvsize = 0, nvalign = 1;
        bool has_vptr = false, empty_class = false, c_compatible = false;
        std::vector<std::pair<TypeId, std::uint64_t>> virtual_base_offsets;
    };

    // One owner per semantic epoch. Externally serialized; references remain
    // stable.
    class Types final
    {
        std::uint64_t          owner_ = ast::identity_detail::allocate_store();
        Target                 target_;
        std::size_t            limit_, parameter_limit_;
        std::deque<Type>       types_;
        std::map<Type, TypeId> ids_;
        std::map<NodeId, RecordDefinition> records_;

        TypeId insert(Type t)
        {
            if (auto p = ids_.find(t); p != ids_.end())
            {
                return p->second;
            }
            if (types_.size() >= limit_)
            {
                fail(Error::Budget, "canonical type budget");
            }
            TypeId id{owner_, std::uint32_t(types_.size() + 1)};
            types_.push_back(std::move(t));
            try
            {
                ids_.emplace(types_.back(), id);
            }
            catch (...)
            {
                types_.pop_back();
                throw;
            }
            return id;
        }

      public:

        explicit Types(
            Target      t          = {},
            std::size_t limit      = 1'000'000,
            std::size_t parameters = 4096
        )
            : target_(t)
            , limit_(limit)
            , parameter_limit_(parameters)
        {
            if (!t.valid() || limit < unsigned(Builtin::Count)
                || limit >= std::numeric_limits<std::uint32_t>::max()
                || !parameters)
            {
                throw std::invalid_argument("invalid target/type budget");
            }
            for (unsigned i = 0; i < unsigned(Builtin::Count); ++i)
            {
                insert({.builtin = Builtin(i)});
            }
        }

        Types(Types const&)            = delete;
        Types& operator=(Types const&) = delete;

        [[nodiscard]] Target target() const noexcept
        {
            return target_;
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return types_.size();
        }

        [[nodiscard]] bool owns(TypeId id) const noexcept
        {
            return id.owner == owner_ && id.slot && id.slot <= types_.size();
        }

        [[nodiscard]] Type const& get(TypeId id) const&
        {
            if (!owns(id))
            {
                fail_diag(
                    Error::Type,
                    0x00260001u,
                    "foreign or invalid TypeId (slot=" + std::to_string(id.slot)
                        + ", owner=" + std::to_string(id.owner) + ")"
                );
            }
            return types_[id.slot - 1];
        }

        [[nodiscard]] TypeId builtin(Builtin b) const
        {
            if (b >= Builtin::Count)
            {
                fail(Error::Type, "unknown builtin");
            }
            return {owner_, unsigned(b) + 1};
        }

        // Opaque compile-time reflection type, without a target layout.
        [[nodiscard]] TypeId meta_info()
        {
            return insert({.kind = TypeKind::MetaInfo});
        }

        [[nodiscard]] TypeId qualify(TypeId id, CV cv)
        {
            if (cv > CV::ConstVolatile)
            {
                fail(Error::Type, "invalid cv");
            }
            std::vector<std::uint64_t> extents;
            while (get(id).kind == TypeKind::Array)
            {
                if (extents.size() >= 4096)
                {
                    fail(Error::Budget, "array qualification depth");
                }
                extents.push_back(get(id).extent);
                id = get(id).element;
            }
            auto t = get(id);
            if (t.kind != TypeKind::LReference && t.kind != TypeKind::RReference
                && t.kind != TypeKind::Function)
            {
                t.cv = merge(t.cv, cv);
                id   = insert(std::move(t));
            }
            for (auto i = extents.rbegin(); i != extents.rend(); ++i)
            {
                id = array(id, *i);
            }
            return id;
        }

        // Array cv is inherited from its ultimate element, not its outer node.
        [[nodiscard]] CV cv_qualifiers(TypeId id) const
        {
            std::size_t fuel = 4096;
            while (get(id).kind == TypeKind::Array)
            {
                if (!fuel--)
                {
                    fail(Error::Budget, "array qualification depth");
                }
                id = get(id).element;
            }
            return get(id).cv;
        }

        [[nodiscard]] TypeId remove_cv(TypeId id, CV remove)
        {
            if (remove > CV::ConstVolatile)
            {
                fail(Error::Type, "invalid cv mask");
            }
            if (get(id).kind == TypeKind::Function)
            {
                return id;
            }
            std::vector<std::uint64_t> extents;
            while (get(id).kind == TypeKind::Array)
            {
                if (extents.size() >= 4096)
                {
                    fail(Error::Budget, "array qualification depth");
                }
                extents.push_back(get(id).extent);
                id = get(id).element;
            }
            auto t  = get(id);
            auto cv = CV(unsigned(t.cv) & ~unsigned(remove));
            if (cv != t.cv)
            {
                t.cv = cv;
                id   = insert(std::move(t));
            }
            for (auto i = extents.rbegin(); i != extents.rend(); ++i)
            {
                id = array(id, *i);
            }
            return id;
        }

        [[nodiscard]] TypeId unqualify(TypeId id)
        {
            return remove_cv(id, CV::ConstVolatile);
        }

        // Const lookup: the cv-unqualified variant if it already exists,
        // otherwise the id itself (never interns).
        [[nodiscard]] TypeId unqualified_existing(TypeId id) const
        {
            auto t = get(id);
            if (t.cv == CV::None)
            {
                return id;
            }
            t.cv    = CV::None;
            auto it = ids_.find(t);
            return it == ids_.end() ? id : it->second;
        }

        [[nodiscard]] bool is_void(TypeId id) const
        {
            auto& t = get(id);
            return t.kind == TypeKind::Builtin && t.builtin == Builtin::Void;
        }

        [[nodiscard]] bool reference(TypeId id) const
        {
            auto k = get(id).kind;
            return k == TypeKind::LReference || k == TypeKind::RReference;
        }

        [[nodiscard]] TypeId remove_reference(TypeId id) const
        {
            return reference(id) ? get(id).element : id;
        }

        [[nodiscard]] TypeId pointer(TypeId id, CV cv = CV::None)
        {
            (void)get(id);
            if (reference(id) || cv > CV::ConstVolatile)
            {
                fail(Error::Type, "pointer to reference or invalid cv");
            }
            return insert({.kind = TypeKind::Pointer, .cv = cv, .element = id});
        }

        // Canonical pointer-to-member type. No ABI layout is guessed.
        [[nodiscard]] TypeId member_pointer(TypeId owner, TypeId element)
        {
            auto& o = get(owner);
            if (o.kind != TypeKind::Record || reference(element)
                || is_void(element))
            {
                fail(Error::Type, "invalid member pointer type");
            }
            return insert(
                {.kind    = TypeKind::MemberPointer,
                 .element = element,
                 .entity  = o.entity}
            );
        }

        [[nodiscard]] TypeId ref(TypeId id, bool lvalue)
        {
            (void)get(id);
            if (is_void(id))
            {
                fail(Error::Type, "reference to void");
            }
            if (reference(id))
            {
                lvalue |= get(id).kind == TypeKind::LReference;
                id = get(id).element;
            }
            return insert(
                {.kind = lvalue ? TypeKind::LReference : TypeKind::RReference,
                 .element = id}
            );
        }

        [[nodiscard]] TypeId array(TypeId id, std::uint64_t count)
        {
            auto& t = get(id);
            if (reference(id) || is_void(id) || t.kind == TypeKind::Function
                || (t.kind == TypeKind::Array && !t.extent))
            {
                fail(Error::Type, "invalid array element");
            }
            return insert(
                {.kind = TypeKind::Array, .element = id, .extent = count}
            );
        }

        [[nodiscard]] TypeId microsoft_abi(TypeId id)
        {
            auto signature = get(id);
            if (signature.kind != TypeKind::Function || signature.msabi)
                fail(Error::Type, "luna_msabi requires an unmarked function");
            signature.msabi = true;
            return insert(std::move(signature));
        }

        [[nodiscard]] TypeId function(
            TypeId              result,
            std::vector<TypeId> params,
            bool                variadic = false,
            bool                noex     = false,
            CV                  cv       = CV::None,
            bool                msabi    = false
        )
        {
            auto k = get(result).kind;
            if (k == TypeKind::Array || k == TypeKind::Function
                || params.size() > parameter_limit_)
            {
                fail(Error::Type, "invalid function signature");
            }
            if (params.size() == 1 && is_void(params.front())
                && get(params.front()).cv == CV::None && !variadic)
            {
                params.clear();
            }
            for (auto& id : params)
            {
                auto& p = get(id);
                if (is_void(id))
                {
                    fail(Error::Type, "void parameter");
                }
                if (p.kind == TypeKind::Array)
                {
                    id = pointer(p.element);
                }
                else if (p.kind == TypeKind::Function)
                {
                    id = pointer(id);
                }
                else if (!reference(id))
                {
                    id = unqualify(id);
                }
            }
            return insert(
                {.kind       = TypeKind::Function,
                 .cv         = cv,
                 .element    = result,
                 .parameters = std::move(params),
                 .variadic   = variadic,
                 .noexcept_  = noex,
                 .msabi      = msabi}
            );
        }

        [[nodiscard]] TypeId nominal(
            TypeKind kind,
            NodeId   entity,
            TypeId   underlying  = {},
            bool     scoped_enum = false
        )
        {
            if (!entity
                || (kind != TypeKind::Record && kind != TypeKind::Enum
                    && kind != TypeKind::Dependent))
            {
                fail(Error::Type, "invalid nominal type");
            }
            if (kind == TypeKind::Enum)
            {
                if (!integral(underlying))
                {
                    fail(Error::Type, "invalid enum underlying");
                }
            }
            else if (underlying || scoped_enum)
            {
                fail(Error::Type, "unexpected nominal type metadata");
            }
            return insert(
                {.kind        = kind,
                 .element     = underlying,
                 .entity      = entity,
                 .scoped_enum = scoped_enum}
            );
        }

        [[nodiscard]] std::optional<IntegerType> integral(TypeId id) const
        {
            auto& t = get(id);
            return t.kind == TypeKind::Builtin
                       ? integer_type(t.builtin, target_)
                       : std::nullopt;
        }

        [[nodiscard]] std::optional<IntegerType> representation(TypeId id) const
        {
            auto& t = get(id);
            return integral(t.kind == TypeKind::Enum ? t.element : id);
        }

        [[nodiscard]] bool unscoped_enum(TypeId id) const
        {
            auto& t = get(id);
            return t.kind == TypeKind::Enum && !t.scoped_enum;
        }

        [[nodiscard]] RecordDefinition const* record(TypeId id) const&
        {
            auto& t = get(id);
            if (t.kind != TypeKind::Record)
            {
                return nullptr;
            }
            auto it = records_.find(t.entity);
            return it == records_.end() ? nullptr : &it->second;
        }

        // Non-polymorphic ordinary members and nonempty nonvirtual bases with
        // no base tail padding. EBO, virtual layout and special ABI cases
        // are deliberately not approximated.
        RecordDefinition const& define_record(
            TypeId                    id,
            bool                      is_union,
            std::vector<RecordMember> members,
            std::vector<RecordBase>   bases              = {},
            RecordTraits              traits             = {},
            std::uint64_t             explicit_alignment = 0
        );

        [[nodiscard]] bool floating(TypeId id) const
        {
            auto& t = get(id);
            return t.kind == TypeKind::Builtin && t.builtin >= Builtin::Float
                   && t.builtin <= Builtin::LongDouble;
        }

        [[nodiscard]] bool arithmetic(TypeId id) const
        {
            return integral(id).has_value() || floating(id);
        }

        [[nodiscard]] TypeId promote(TypeId id)
        {
            id = unqualify(id);
            if (unscoped_enum(id))
            {
                id = get(id).element;
            }
            auto i = integral(id);
            if (!i)
            {
                return id;
            }
            auto b = get(id).builtin;
            if (b == Builtin::Char16 || b == Builtin::Char32
                || b == Builtin::WChar || b == Builtin::Char8)
            {
                auto max = mask(i->format.width - (i->format.sign ? 1 : 0));
                for (auto x :
                     {Builtin::Int,
                      Builtin::UInt,
                      Builtin::Long,
                      Builtin::ULong,
                      Builtin::LongLong,
                      Builtin::ULongLong})
                {
                    auto f = integer_type(x, target_)->format;
                    if (max <= mask(f.width - (f.sign ? 1 : 0))
                        && (!i->format.sign || f.sign))
                    {
                        return builtin(x);
                    }
                }
                fail(Error::Type, "no integral promotion");
            }
            if (i->rank >= 3)
            {
                return id;
            }
            return builtin(
                i->format.sign || i->format.width < target_.int_bits
                    ? Builtin::Int
                    : Builtin::UInt
            );
        }

        [[nodiscard]] TypeId common_arithmetic(TypeId a, TypeId b)
        {
            if (!arithmetic(a) || !arithmetic(b))
            {
                fail(Error::Type, "non-arithmetic operands");
            }
            if (floating(a) || floating(b))
            {
                if (!floating(a))
                {
                    return unqualify(b);
                }
                if (!floating(b))
                {
                    return unqualify(a);
                }
                return builtin(std::max(get(a).builtin, get(b).builtin));
            }
            a = promote(a);
            b = promote(b);
            if (a == b)
            {
                return a;
            }
            auto x = *integral(a), y = *integral(b);
            if (x.format.sign == y.format.sign)
            {
                return x.rank >= y.rank ? a : b;
            }
            if (!x.format.sign)
            {
                std::swap(a, b);
                std::swap(x, y);
            }
            if (y.rank >= x.rank)
            {
                return b;
            }
            if (x.format.width > y.format.width)
            {
                return a;
            }
            return builtin(x.unsigned_peer);
        }
    };

    inline Layout object_layout(
        Types const& t,
        TypeId       id,
        std::size_t  budget   = 4096,
        bool         internal = false
    )
    {
        auto          a     = t.target();
        std::uint64_t count = 1;
        for (;;)
        {
            if (!budget--)
            {
                fail(Error::Budget, "layout depth");
            }
            auto& v = t.get(id);
            if (v.kind == TypeKind::Array)
            {
                if (!v.extent)
                {
                    fail(Error::Type, "incomplete array layout");
                }
                if (v.extent
                    > std::numeric_limits<std::uint64_t>::max() / count)
                {
                    fail(Error::Overflow, "array layout overflow");
                }
                count *= v.extent;
                id = v.element;
                continue;
            }
            if (v.kind == TypeKind::LReference || v.kind == TypeKind::RReference
                || v.kind == TypeKind::Enum)
            {
                id = v.element;
                continue;
            }
            Layout l;
            if (v.kind == TypeKind::Pointer || v.kind == TypeKind::MemberPointer
                || v.kind == TypeKind::MetaInfo)
            {
                l = {a.pointer_bits / 8u, a.pointer_align};
            }
            else if (v.kind == TypeKind::Builtin)
            {
                using B = Builtin;
                switch (v.builtin)
                {
                    case B::Bool:
                    case B::Char:
                    case B::SChar:
                    case B::UChar:
                    case B::Char8:
                        l = {1, 1};
                        break;
                    case B::Char16:
                        l = {2, 2};
                        break;
                    case B::Char32:
                        l = {4, 4};
                        break;
                    case B::WChar:
                        l = {a.wchar_bits / 8u, a.wchar_align};
                        break;
                    case B::Short:
                    case B::UShort:
                        l = {a.short_bits / 8u, a.short_align};
                        break;
                    case B::Int:
                    case B::UInt:
                        l = {a.int_bits / 8u, a.int_align};
                        break;
                    case B::Long:
                    case B::ULong:
                        l = {a.long_bits / 8u, a.long_align};
                        break;
                    case B::LongLong:
                    case B::ULongLong:
                        l = {a.long_long_bits / 8u, a.long_long_align};
                        break;
                    case B::Float:
                        l = {a.float_size, a.float_align};
                        break;
                    case B::Double:
                        l = {a.double_size, a.double_align};
                        break;
                    case B::LongDouble:
                        l = {a.long_double_size, a.long_double_align};
                        break;
                    case B::Nullptr:
                        l = {a.pointer_bits / 8u, a.pointer_align};
                        break;
                    default:
                        fail(Error::Type, "void has no object layout");
                }
            }
            else if (v.kind == TypeKind::Record)
            {
                auto p = t.record(id);
                if (!p)
                {
                    fail(Error::Type, "incomplete record has no object layout");
                }
                if (!p->abi_known && !internal)
                {
                    fail(
                        Error::Unsupported,
                        "polymorphic record requires target ABI layout"
                    );
                }
                l = p->layout;
            }
            else if (v.kind == TypeKind::Function)
            {
                fail(Error::Type, "function has no object layout");
            }
            else
            {
                fail(
                    Error::Unsupported,
                    "dependent object layout not established"
                );
            }
            if (count > std::numeric_limits<std::uint64_t>::max() / l.size
                || count * l.size > mask(a.pointer_bits))
            {
                fail(Error::Overflow, "target object size overflow");
            }
            l.size *= count;
            return l;
        }
    }

    inline RecordDefinition const& Types::define_record(
        TypeId                    id,
        bool                      is_union,
        std::vector<RecordMember> members,
        std::vector<RecordBase>   bases,
        RecordTraits              traits,
        std::uint64_t             explicit_alignment
    )
    {
        auto& t = get(id);
        if (t.kind != TypeKind::Record || t.cv != CV::None
            || records_.contains(t.entity))
        {
            fail(Error::Conflict, "invalid or repeated record definition");
        }
        if (members.size() > limit_ || bases.size() > limit_ - members.size())
        {
            fail(Error::Budget, "record member/base budget");
        }
        if (is_union && !bases.empty())
        {
            fail(Error::Type, "union cannot have bases");
        }
        std::set<std::string_view> names;
        std::uint64_t              size = 0, alignment = 1;
        bool trivial  = !traits.user_constructor
                        && !traits.default_member_initializer
                        && !traits.user_destructor;
        auto maximum  = mask(target_.pointer_bits);
        auto align_up = [&](std::uint64_t n, std::uint64_t a)
        {
            if (!std::has_single_bit(a) || n > maximum || a - 1 > maximum - n)
            {
                fail(Error::Overflow, "record layout alignment overflow");
            }
            return (n + a - 1) & ~(a - 1);
        };
        // Track all base subobjects; duplicate direct bases are ill-formed,
        // repeated indirect bases get independent semantic identities; their
        // physical ABI is not published.
        std::set<NodeId>    direct_bases, all_bases;
        std::set<TypeId>    shared, visited_virtual;
        std::vector<TypeId> virtual_bases;
        std::size_t         base_fuel = limit_;
        for (auto& b : bases)
        {
            if (auto* r = record(b.type); r && r->traits.polymorphic)
            {
                traits.polymorphic = true;
            }
        }
        if (traits.polymorphic)
        {
            trivial = false;
        }
        bool const npabi     = !is_union && target_.pointer_bits == 64
                               && target_.pointer_align == 8;
        bool       abi_known = npabi || !traits.polymorphic;
        bool       aggregate = !traits.user_constructor && !traits.polymorphic;
        if (traits.polymorphic
            && (is_union
                || std::ranges::any_of(
                    bases,
                    [](auto& b)
                    {
                        return b.access != Access::Public;
                    }
                )))
        {
            fail(
                Error::Unsupported,
                "polymorphic record requires public nonvirtual inheritance"
            );
        }
        for (auto& b : bases)
        {
            auto& bt = get(b.type);
            if (bt.kind != TypeKind::Record || bt.cv != CV::None || !b.syntax
                || b.access > Access::Private
                || !direct_bases.insert(bt.entity).second)
            {
                fail(Error::Type, "invalid or duplicate direct base");
            }
            auto* r = record(b.type);
            if (!r || r->is_union)
            {
                fail(Error::Type, "base must be a complete non-union class");
            }
            auto add_virtual = [&](TypeId v)
            {
                if (!base_fuel--)
                {
                    fail(Error::Budget, "virtual base plan budget");
                }
                if (shared.insert(v).second)
                {
                    virtual_bases.push_back(v);
                }
            };
            for (auto v : r->virtual_bases)
            {
                add_virtual(v);
            }
            if (b.is_virtual)
            {
                add_virtual(b.type);
            }
            if (b.is_virtual || !r->virtual_bases.empty())
            {
                if (!npabi)
                {
                    abi_known = false;
                }
                aggregate = false;
                trivial   = false;
            }
            // The initialization plan above includes inherited virtual bases.
            // Traverse each physical virtual subobject just once, including
            // its non-virtual ancestors (basic_ios -> ios_base, for example).
            std::vector<TypeId> pending;
            auto enqueue = [&](RecordBase const& edge)
            {
                if (!npabi || !edge.is_virtual || visited_virtual.insert(edge.type).second)
                    pending.push_back(edge.type);
            };
            enqueue(b);
            while (!pending.empty())
            {
                auto x = pending.back();
                pending.pop_back();
                auto& v = get(x);
                if (!base_fuel--)
                {
                    fail(Error::Budget, "base graph budget");
                }
                if (!all_bases.insert(v.entity).second)
                {
                    abi_known = false;
                }
                auto* def = record(x);
                if (!def)
                {
                    fail(Error::Conflict, "incomplete stored base");
                }
                if (def->bases.size() > base_fuel
                    || pending.size() > base_fuel - def->bases.size())
                {
                    fail(Error::Budget, "base graph budget");
                }
                for (auto& sub : def->bases)
                {
                    if (traits.polymorphic && sub.access != Access::Public)
                    {
                        fail(
                            Error::Unsupported,
                            "nonpublic edge in polymorphic hierarchy"
                        );
                    }
                    enqueue(sub);
                }
            }
            if (!npabi
                && (r->traits.user_constructor || r->traits.user_destructor))
            {
                fail(
                    Error::Unsupported,
                    "base with user-declared special members requires target "
                    "ABI and access rules"
                );
            }
            abi_known &= r->abi_known;
            if (!npabi && r->abi_known
                && (!r->data_size || r->data_size != r->layout.size))
            {
                if (!traits.polymorphic && !b.is_virtual
                    && r->virtual_bases.empty())
                {
                    fail(
                        Error::Unsupported,
                        "empty or tail-padded base requires full target ABI"
                    );
                }
                abi_known = false;
            }
            alignment = std::max(alignment, r->layout.alignment);
            b.offset  = align_up(size, r->layout.alignment);
            if (r->layout.size > maximum - b.offset)
            {
                fail(Error::Overflow, "base layout overflow");
            }
            size = b.offset + r->layout.size;
            trivial &= r->trivial_default;
            aggregate &= b.access == Access::Public;
        }
        for (auto& m : members)
        {
            if (m.name.empty() || !m.syntax || m.access > Access::Private
                || !names.insert(m.name).second)
            {
                fail(Error::Type, "invalid or duplicate record member");
            }
            auto& mt = get(m.type);
            if (is_void(m.type) || mt.kind == TypeKind::Function)
            {
                fail(Error::Type, "invalid non-object record data member type");
            }
            if (mt.kind == TypeKind::Dependent)
            {
                fail(
                    Error::Unsupported,
                    "record member requires special ABI layout"
                );
            }
            if (reference(m.type))
            {
                if (is_union)
                {
                    fail(Error::Type, "union reference member");
                }
                auto& e = get(mt.element);
                if (mt.kind != TypeKind::LReference
                    || (!arithmetic(mt.element) && e.kind != TypeKind::Pointer
                        && e.kind != TypeKind::Record
                        && e.kind != TypeKind::Enum)
                    || contains(e.cv, CV::Volatile))
                {
                    fail(
                        Error::Unsupported,
                        "reference member outside supported scalar lvalue "
                        "subset"
                    );
                }
                trivial = false;
            }
            aggregate &= m.access == Access::Public;
            auto layout =
                reference(m.type)
                    ? Layout{target_.pointer_bits / 8u, target_.pointer_align}
                    : object_layout(*this, m.type, 4096, true);
            // Packing changes placement, never the size or internal layout
            // of a nested object. Explicit member alignments still win.
            if (traits.packed)
                layout.alignment = 1;
            if (m.explicit_alignment)
            {
                if (!std::has_single_bit(m.explicit_alignment))
                {
                    fail(Error::Type, "invalid member alignment");
                }
                if (m.explicit_alignment > target_.max_explicit_alignment)
                {
                    fail(
                        Error::Unsupported,
                        "member alignment outside target policy"
                    );
                }
                if (m.explicit_alignment < layout.alignment)
                {
                    fail(
                        Error::Type,
                        "member alignment weakens natural alignment"
                    );
                }
                layout.alignment = m.explicit_alignment;
            }
            alignment = std::max(alignment, layout.alignment);
            m.offset  = is_union ? 0 : align_up(size, layout.alignment);
            if (layout.size > maximum - m.offset)
            {
                fail(Error::Overflow, "record size overflow");
            }
            size         = std::max(size, m.offset + layout.size);
            auto element = m.type;
            while (get(element).kind == TypeKind::Array)
            {
                element = get(element).element;
            }
            auto& e = get(element);
            if (e.kind == TypeKind::Record && !record(element)->abi_known)
            {
                abi_known = false;
            }
            if (contains(e.cv, CV::Const)
                || (e.kind == TypeKind::Record
                    && !record(element)->trivial_default))
            {
                trivial = false;
            }
        }
        // A union with const members or a const subobject may have a deleted
        // default constructor; treat it conservatively in the source adapter.
        if (is_union && !members.empty())
        {
            trivial = false;
        }
        if (explicit_alignment)
        {
            if (!std::has_single_bit(explicit_alignment))
            {
                fail(Error::Type, "invalid record alignment");
            }
            if (explicit_alignment > target_.max_explicit_alignment)
            {
                fail(
                    Error::Unsupported,
                    "record alignment outside target policy"
                );
            }
            if (explicit_alignment < alignment)
            {
                fail(Error::Type, "record alignment weakens natural alignment");
            }
            alignment = explicit_alignment;
        }
        if (!abi_known
            && (explicit_alignment
                || std::ranges::any_of(
                    members,
                    [](auto const& m)
                    {
                        return m.explicit_alignment != 0;
                    }
                )))
        {
            fail(
                Error::Unsupported,
                "explicit alignment on unknown ABI layout"
            );
        }
        std::uint64_t nvsize = size, nvalign = alignment;
        bool          c_compat = false, has_vptr = false,
                      empty_class = !is_union && members.empty() && virtual_bases.empty()
                                    && !traits.polymorphic;
        std::vector<std::pair<TypeId, std::uint64_t>> vbase_offsets;
        if (npabi && abi_known)
        {
            namespace np = light::npabi;
            if (traits.packed && (!bases.empty() || traits.polymorphic))
                fail(Error::Unsupported, "packing classes with bases or virtual methods");
            np::ClassIn in;
            in.dynamic = traits.polymorphic || !virtual_bases.empty();
            // RFC 8.1: standard layout, no bases, no virtuals,
            // scalar/C-compatible members of one access level.
            c_compat        = bases.empty() && !traits.polymorphic
                              && std::ranges::all_of(
                                  members,
                                  [&](auto& m)
                                  {
                               if (reference(m.type)
                                   || m.access != members.front().access)
                               {
                                   return false;
                               }
                               auto e = m.type;
                               while (get(e).kind == TypeKind::Array)
                               {
                                   e = get(e).element;
                               }
                               auto& et = get(e);
                               if (et.kind != TypeKind::Record)
                               {
                                   return true;
                               }
                               auto* r = record(e);
                               return r && r->c_compatible;
                                  }
                              );
            in.c_compatible = c_compat;
            std::set<std::uint32_t> direct_virtual;
            auto                    base_in = [&](TypeId bt, bool virt)
            {
                auto*      r = record(bt);
                np::BaseIn x;
                x.size    = r->layout.size;
                x.align   = r->nvalign;
                x.dsize   = r->nvsize;
                x.empty   = r->empty_class;
                x.dynamic = r->traits.polymorphic || !r->virtual_bases.empty();
                x.is_virtual = virt;
                x.type_id    = unqualify(bt).slot;
                return x;
            };
            for (auto& b : bases)
            {
                in.bases.push_back(base_in(b.type, b.is_virtual));
                if (b.is_virtual)
                {
                    direct_virtual.insert(b.type.slot);
                }
                empty_class &= in.bases.back().empty && !b.is_virtual;
            }
            for (auto v : virtual_bases)
            {
                if (!direct_virtual.contains(v.slot))
                {
                    in.bases.push_back(base_in(v, true));
                }
            }
            for (auto& m : members)
            {
                auto lay =
                    reference(m.type)
                        ? Layout{target_.pointer_bits / 8u, target_.pointer_align}
                        : object_layout(*this, m.type, 4096, true);
                np::MemberIn x;
                x.size = lay.size;
                x.align =
                    m.explicit_alignment ? m.explicit_alignment : (traits.packed ? 1 : lay.alignment);
                x.no_unique_address = m.no_unique_address;
                if (auto* r = get(m.type).kind == TypeKind::Record
                                  ? record(m.type)
                                  : nullptr)
                {
                    x.empty   = r->empty_class;
                    x.type_id = unqualify(m.type).slot;
                    x.dsize   = r->data_size;
                }
                in.members.push_back(x);
            }
            auto out  = np::LayoutClass(in);
            size      = out.dsize;
            alignment = std::max<std::uint64_t>(
                out.align,
                explicit_alignment ? explicit_alignment : 1
            );
            nvsize   = out.nvsize;
            nvalign  = out.nvalign;
            has_vptr = out.has_vptr;
            for (std::size_t i = 0; i < bases.size(); ++i)
            {
                bases[i].offset = out.base_offset[i];
                if (bases[i].is_virtual)
                {
                    vbase_offsets.emplace_back(
                        bases[i].type,
                        out.base_offset[i]
                    );
                }
            }
            // Indirect virtual bases were appended in initialization order.
            std::size_t indirect = bases.size();
            for (auto v : virtual_bases)
            {
                if (!direct_virtual.contains(v.slot))
                    vbase_offsets.emplace_back(v, out.base_offset.at(indirect++));
            }
            for (std::size_t i = 0; i < members.size(); ++i)
            {
                members[i].offset = out.member_offset[i];
            }
            empty_class = !is_union && members.empty() && virtual_bases.empty()
                          && !traits.polymorphic
                          && std::ranges::all_of(
                              in.bases,
                              [](auto& b)
                              {
                                  return b.empty && !b.is_virtual;
                              }
                          );
        }
        RecordDefinition d{
            is_union,
            std::move(members),
            {align_up(std::max<std::uint64_t>(1, size), alignment), alignment},
            trivial,
            std::move(bases),
            size,
            aggregate,
            traits,
            abi_known,
            std::move(virtual_bases),
            nvsize,
            nvalign,
            has_vptr,
            empty_class,
            c_compat,
            std::move(vbase_offsets)
        };
        return records_.emplace(t.entity, std::move(d)).first->second;
    }

    struct TypedInteger
    {
        TypeId  type;
        Integer value;
    };

    // [lex.icon], exact magnitude; no locale or strtod. Extended integer widths
    // are unsupported.
    inline TypedInteger integer_literal(
        Types&           types,
        std::string_view s,
        bool             octal_prefix = false
    )
    {
        if (s.empty())
        {
            fail(Error::Type, "empty integer literal");
        }
        unsigned    base = 10;
        std::size_t p    = 0;
        if (s.size() > 1 && s[0] == '0')
        {
            if (s[1] == 'x' || s[1] == 'X')
            {
                base = 16;
                p    = 2;
            }
            else if (s[1] == 'b' || s[1] == 'B')
            {
                base = 2;
                p    = 2;
            }
            else if (s[1] == 'o' || s[1] == 'O')
            {
                if (!octal_prefix)
                {
                    fail(Error::Type, "0o disabled");
                }
                base = 8;
                p    = 2;
            }
            else
            {
                base = 8;
            }
        }
        else if (s == "0")
        {
            base = 8;
        }
        auto digit = [](char c) -> unsigned
        {
            if (c >= '0' && c <= '9')
            {
                return unsigned(c - '0');
            }
            if (c >= 'a' && c <= 'f')
            {
                return unsigned(c - 'a' + 10);
            }
            if (c >= 'A' && c <= 'F')
            {
                return unsigned(c - 'A' + 10);
            }
            return 255;
        };
        std::uint64_t value = 0;
        bool          seen = false, sep = false;
        for (; p < s.size(); ++p)
        {
            char c = s[p];
            if (c == '\'')
            {
                if (!seen || sep)
                {
                    fail(Error::Type, "bad digit separator");
                }
                sep = true;
                continue;
            }
            auto d = digit(c);
            if (d >= base)
            {
                if (c >= '0' && c <= '9')
                {
                    fail(Error::Type, "invalid digit");
                }
                break;
            }
            if (value > (std::numeric_limits<std::uint64_t>::max() - d) / base)
            {
                fail(
                    Error::Unsupported,
                    "integer literal exceeds supported 64 bits"
                );
            }
            value = value * base + d;
            seen  = true;
            sep   = false;
        }
        if (!seen || sep)
        {
            fail(Error::Type, "missing integer digit");
        }
        std::string suffix(s.substr(p));
        if (suffix.size() > 3)
        {
            fail(Error::Unsupported, "unsupported integer suffix");
        }
        if (suffix.find("lL") != std::string::npos
            || suffix.find("Ll") != std::string::npos)
        {
            fail(Error::Type, "mixed long long suffix");
        }
        for (char& c : suffix)
        {
            if (c >= 'A' && c <= 'Z')
            {
                c = char(c - 'A' + 'a');
            }
        }
        using B = Builtin;
        std::vector<B> choices;
        bool           dec = base == 10;
        if (suffix.empty())
        {
            choices = dec ? std::vector{B::Int, B::Long, B::LongLong}
                          : std::vector{
                                B::Int,
                                B::UInt,
                                B::Long,
                                B::ULong,
                                B::LongLong,
                                B::ULongLong
                            };
        }
        else if (suffix == "u")
        {
            choices = {B::UInt, B::ULong, B::ULongLong};
        }
        else if (suffix == "l")
        {
            choices =
                dec ? std::vector{B::Long, B::LongLong}
                    : std::vector{B::Long, B::ULong, B::LongLong, B::ULongLong};
        }
        else if (suffix == "ul" || suffix == "lu")
        {
            choices = {B::ULong, B::ULongLong};
        }
        else if (suffix == "ll")
        {
            choices = dec ? std::vector{B::LongLong}
                          : std::vector{B::LongLong, B::ULongLong};
        }
        else if (suffix == "ull" || suffix == "llu")
        {
            choices = {B::ULongLong};
        }
        else if (suffix == "z" || suffix == "uz" || suffix == "zu")
        {
            auto t = types.target();
            auto b = t.pointer_bits == t.int_bits    ? B::Int
                     : t.pointer_bits == t.long_bits ? B::Long
                                                     : B::LongLong;
            auto u = integer_type(b, t)->unsigned_peer;
            if (suffix != "z")
            {
                choices = {u};
            }
            else
            {
                choices = dec ? std::vector{b} : std::vector{b, u};
            }
        }
        else
        {
            fail(Error::Type, "invalid integer suffix");
        }
        for (auto b : choices)
        {
            auto f = integer_type(b, types.target())->format;
            if (value <= mask(f.width - (f.sign ? 1 : 0)))
            {
                return {types.builtin(b), Integer::make(f, value)};
            }
        }
        fail(
            Error::Unsupported,
            "no supported literal type represents the magnitude"
        );
    }
}  // namespace light::sema
