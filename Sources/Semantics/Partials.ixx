/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Records;

export namespace luna::sema
{
    auto ParameterType(Id index) noexcept -> Type
    {
        return static_cast<Type>((static_cast<unsigned long long>(index + 1) << 32) | Bits(Type::Dependent));
    }

    auto BindPattern(Type part, Type type, Signature& bindings) noexcept -> bool
    {
        if (Base(part) != Type::Dependent) return part == type;
        Id index = RecordId(part) - 1;
        if (index >= parameter_limit) return false;
        if (GetReference(part))
        {
            if (Rref(part) != Rref(type) || Lref(part) != Lref(type)) return false;
            type = static_cast<Type>(Bits(type) & ~(lref_bit | rref_bit | 0ull));
        }
        else if (GetReference(type) && (Pointer(part) || Constant(part))) return false;
        while (Pointer(part))
        {
            if (!Pointer(type) || Constant(part) != Constant(type)) return false;
            part = Pointee(part);
            type = Pointee(type);
        }
        if (Constant(part))
        {
            if (!Constant(type)) return false;
            type = GetObject(type);
        }
        while (bindings.count <= index) bindings.types[bindings.count++] = Type::Invalid;
        if (bindings.types[index] != Type::Invalid && bindings.types[index] != type) return false;
        bindings.types[index] = type;
        return true;
    }

    // Match the outer layers of the pattern. Repeated parameters must
    // deduce exactly the same type, including any remaining qualifiers.
    auto MatchArguments(const Store& s, const Signature& pattern, const Signature& actual, Signature& bindings) noexcept -> bool
    {
        if (pattern.count != actual.count) return false;
        bindings.count = 0;
        for (Id i = 0; i < pattern.count; ++i)
        {
            Type part = pattern.types[i];
            Type type = actual.types[i];
            if (Base(part) == Type::Array)
            {
                if (Base(type) != Type::Array) return false;
                const auto& formal = s.symbols[RecordId(part)];
                const auto& actualArray = s.symbols[RecordId(type)];
                if (!BindPattern(formal.argument, actualArray.argument, bindings)) return false;
                part = formal.element_type;
                type = actualArray.element_type;
            }
            if (!BindPattern(part, type, bindings)) return false;
        }
        return true;
    }

    auto MoreSpecialized(const Store& s, const Signature& a, const Signature& b) noexcept -> bool
    {
        Signature scratch{};
        return MatchArguments(s, b, a, scratch) && !MatchArguments(s, a, b, scratch);
    }

    auto SelectPartial(Expressions& e, Id primary, const Signature& args, Cursor use, Id& winner) noexcept -> bool
    {
        auto& s = e.store;
        Id head = s.symbols[primary].overload;
        Signature scratch{};
        for (Id i = head; i != none && s.Step(); i = s.symbols[i].overload)
        {
            const auto& sig = s.signatures[s.symbols[i].signature];
            if (!MatchArguments(s, sig, args, scratch)) continue;
            if (winner == none || MoreSpecialized(s, sig, s.signatures[s.symbols[winner].signature])) winner = i;
        }
        if (winner == none) return true;
        const auto& selected = s.signatures[s.symbols[winner].signature];
        for (Id i = head; i != none && s.Step(); i = s.symbols[i].overload)
        {
            if (i == winner) continue;
            const auto& sig = s.signatures[s.symbols[i].signature];
            if (!MatchArguments(s, sig, args, scratch) || MoreSpecialized(s, selected, sig)) continue;
            s.Report(Code::TemplateAmbiguousPartialSpecialization, use.begin, e.End(use), winner);
            return false;
        }
        return true;
    }
}
