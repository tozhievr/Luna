/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Store;
export import Diagnostics.Codes;

export namespace luna::sema
{
    using Id = unsigned;
    using Code = diag::DiagnosticEngineErrorCode;
    constexpr Id none = ast::invalid;
    constexpr unsigned parameter_limit = 16;

    enum class Status : unsigned { Valid, Invalid, Pending, Unsupported, Limit, Conflict };
    enum class NameKind : unsigned { Variable, Function, Type, Parameter, Namespace, NamespaceAlias, Enumerator, Specialization, Base, ClassTemplate, TemplateValue, Concept };
    enum class Type : unsigned long long { Invalid, Auto, Void, Bool, Char, SChar, UChar, Short, UShort, Int, UInt, Long, ULong, LongLong, ULongLong, Float, Double, LongDouble, Null, Record, ScopedEnum, Dependent, TemplateValue, Array };
    enum class Rank : unsigned { Exact, Promotion, Conversion, User, Impossible };

    auto Equal(Text a, Text b) noexcept -> bool
    {
        if (a.size() != b.size()) return false;
        for (Id i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) return false;
        return true;
    }

    auto Spelling(Type t) noexcept -> Text
    {
        switch (t)
        {
            case Type::Null: return text("std::nullptr_t");
            case Type::Void: return text("void");
            case Type::Bool: return text("bool");
            case Type::Char: return text("char");
            case Type::Int: return text("int");
            case Type::UInt: return text("unsigned int");
            case Type::Long: return text("long");
            case Type::ULong: return text("unsigned long");
            case Type::Float: return text("float");
            case Type::Double: return text("double");
            case Type::SChar: return text("signed char");
            case Type::UChar: return text("unsigned char");
            case Type::Short: return text("short");
            case Type::UShort: return text("unsigned short");
            case Type::LongLong: return text("long long");
            case Type::ULongLong: return text("unsigned long long");
            case Type::LongDouble: return text("long double");
            case Type::Auto: return text("auto");
            default: return text("<invalid>");
        }
    }

    auto Builtin(Text name) noexcept -> Type
    {
        for (Id i = 1; i <= static_cast<Id>(Type::LongDouble); ++i)
            if (Equal(name, Spelling(static_cast<Type>(i)))) return static_cast<Type>(i);
        if (Equal(name, text("unsigned"))) return Type::UInt;
        if (Equal(name, text("signed")) || Equal(name, text("signed int"))) return Type::Int;
        return Type::Invalid;
    }

    auto Promote(Type t) noexcept -> Type
    {
        return t >= Type::Bool && t < Type::Int ? Type::Int : t;
    }

    // Low byte: scalar kind. Four bits count pointer layers. Bits 12..27
    // qualify the base and each successive pointer, from inside to outside.
    constexpr Id pointer_limit = 15;
    constexpr Id lref_bit = 1u << 28;
    constexpr Id rref_bit = 1u << 29;
    constexpr Id zero_bit = 1u << 30;

    auto Bits(Type type) noexcept -> unsigned long long { return static_cast<unsigned long long>(type); }
    auto RecordType(Id symbol) noexcept -> Type
    {
        return static_cast<Type>((static_cast<unsigned long long>(symbol) << 32) | Bits(Type::Record));
    }
    auto RecordId(Type t) noexcept -> Id { return static_cast<Id>(Bits(t) >> 32); }
    auto Base(Type type) noexcept -> Type { return static_cast<Type>(Bits(type) & 255u); }
    auto GetEnumeration(Type type) noexcept -> bool { return Base(type) == Type::ScopedEnum; }
    auto EnumType(Id id) noexcept -> Type
    {
        return static_cast<Type>((static_cast<unsigned long long>(id) << 32) | Bits(Type::ScopedEnum));
    }
    auto GetRecord(Type type) noexcept -> bool { return Base(type) == Type::Record; }
    auto Depth(Type type) noexcept -> Id { return (Bits(type) >> 8) & 15u; }
    auto Pointer(Type type) noexcept -> bool { return Depth(type) != 0; }
    auto Lref(Type type) noexcept -> bool { return (Bits(type) & lref_bit) != 0; }
    auto Rref(Type type) noexcept -> bool { return (Bits(type) & rref_bit) != 0; }
    auto GetReference(Type type) noexcept -> bool { return Lref(type) || Rref(type); }
    auto Qualifier(Id level) noexcept -> Id { return 4096u << level; }
    auto Constant(Type type) noexcept -> bool { return (Bits(type) & Qualifier(Depth(type))) != 0; }
    auto GetObject(Type type) noexcept -> Type
    {
        return static_cast<Type>(Bits(type) & ~(0ull | lref_bit | rref_bit | zero_bit | Qualifier(Depth(type))));
    }

    auto BindType(Type type, bool left, bool readonly) noexcept -> Type
    {
        Id cv = readonly ? Qualifier(Depth(type)) : 0;
        return static_cast<Type>(Bits(GetObject(type)) | cv | (left ? lref_bit : rref_bit));
    }

    auto Address(Type type, bool readonly) noexcept -> Type
    {
        if (GetReference(type) || Depth(type) == pointer_limit) return Type::Invalid;
        Id cv = readonly ? Qualifier(Depth(type)) : 0;
        return static_cast<Type>((Bits(type) | cv) + 256u);
    }

    auto Pointee(Type type) noexcept -> Type
    {
        if (!Pointer(type)) return Type::Invalid;
        return static_cast<Type>(Bits(GetObject(type)) - 256u);
    }

    auto Integral(Type type) noexcept -> bool { return type >= Type::Bool && type <= Type::ULongLong; }
    auto Indirect(Type type) noexcept -> bool { return Pointer(type) || type == Type::Null; }

    auto Compatible(Type from, Type to) noexcept -> bool
    {
        if (RecordId(from) != RecordId(to) || Base(from) != Base(to) || Depth(from) != Depth(to)) return false;
        bool protected_path = true;
        for (Id i = Depth(to); i; --i)
        {
            Id cv = Qualifier(i - 1);
            if ((Bits(from) ^ Bits(to)) & cv)
                if (!protected_path || !(Bits(to) & cv)) return false;
            if (!(Bits(to) & cv)) protected_path = false;
        }
        return true;
    }

    auto GetConversion(Type source, Type target) noexcept -> Rank
    {
        Type from = GetObject(source);
        Type to = GetObject(target);
        if (from < Type::Void || to < Type::Void) return Rank::Impossible;
        if (GetReference(target))
        {
            if (to == Type::Void || (Rref(target) && Lref(source) && from == to)) return Rank::Impossible;
            if (Lref(target) && !Constant(target) && (!Lref(source) || Constant(source) || from != to))
                return Rank::Impossible;
            if (from == to && Constant(source) && !Constant(target)) return Rank::Impossible;
        }
        if (from == to) return Rank::Exact;
        if (from == Type::Void || to == Type::Void) return Rank::Impossible;
        if (Pointer(to))
        {
            if (from == Type::Null || (Bits(source) & zero_bit)) return Rank::Conversion;
            if (!Pointer(from)) return Rank::Impossible;
            if (Compatible(from, to)) return Rank::Exact;
            if (GetObject(Pointee(to)) == Type::Void && (!Constant(Pointee(from)) || Constant(Pointee(to))))
                return Rank::Conversion;
            return Rank::Impossible;
        }
        if (Pointer(from) && to == Type::Bool) return Rank::Conversion;
        if (GetEnumeration(from) || GetEnumeration(to) || GetRecord(from) || GetRecord(to) || Indirect(from) || to == Type::Null) return Rank::Impossible;
        if (Promote(from) == to || (from == Type::Float && to == Type::Double)) return Rank::Promotion;
        return Rank::Conversion;
    }

    // LP64 targets can represent all unsigned int values in long.
    auto Common(Type a, Type b, bool long32) noexcept -> Type
    {
        if (GetEnumeration(a) || GetEnumeration(b) || GetRecord(a) || GetRecord(b) || Indirect(a) || Indirect(b) || a <= Type::Void || b <= Type::Void) return Type::Invalid;
        a = Promote(a);
        b = Promote(b);
        if (long32 && ((a == Type::UInt && b == Type::Long) || (a == Type::Long && b == Type::UInt)))
            return Type::ULong;
        if (!long32 && ((a == Type::ULong && b == Type::LongLong) || (b == Type::ULong && a == Type::LongLong)))
            return Type::ULongLong;
        return a > b ? a : b;
    }

    enum class RefQualifier : unsigned { Unqualified, Lvalue, Rvalue };

    struct Signature
    {
        Type types[parameter_limit];
        bool method_const = false;
        RefQualifier ref = RefQualifier::Unqualified;

        auto AcceptsObject(bool frozen, bool left) const noexcept -> bool
        {
            if (frozen && !method_const) return false;
            if (ref == RefQualifier::Rvalue) return !left;
            return ref != RefQualifier::Lvalue || left || method_const;
        }
        bool generic = false;
        Id constraint = none;
        Id count = 0;

        // Defaults belong to declarations, not to the function type.
        Id defaults = 0;
        Id throwing_defaults = 0;

        auto AcceptsCount(Id provided) const noexcept -> bool
        {
            if (provided > count || count > parameter_limit) return false;
            Id omitted = (1u << count) - (1u << provided);
            return (defaults & omitted) == omitted;
        }

        auto ValidDefaults() const noexcept -> bool
        {
            if (!defaults) return true;
            for (Id i = 0; i < count; ++i)
                if (defaults & (1u << i)) return AcceptsCount(i);
            return false;
        }

        auto Same(const Signature& other) const noexcept -> bool
        {
            if (ref != other.ref || constraint != other.constraint || generic != other.generic || method_const != other.method_const || count != other.count) return false;
            for (Id i = 0; i < count; ++i)
                if (types[i] != other.types[i]) return false;
            return true;
        }
    };

    struct Value
    {
        Type type = Type::Invalid;
        Id symbol = none;
        bool lvalue = false;
        bool readonly = false;
        bool zero = false;
        bool xvalue = false;
        Id origin = none;
        Id extent = 0;
        Id dimension = 0;
        bool through_pointer = false;

        auto GetArgument() const noexcept -> Type
        {
            if (lvalue || xvalue) return BindType(type, lvalue, readonly);
            return zero ? static_cast<Type>(Bits(type) | zero_bit) : type;
        }
    };
}
