/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Deduction;

export namespace luna::sema
{
    auto Viable(Store& store, const Signature& candidate, const Signature& args) noexcept -> bool
    {
        if (!candidate.AcceptsObject(args.method_const, args.ref != RefQualifier::Rvalue)) return false;
        if (!candidate.AcceptsCount(args.count) || args.count > parameter_limit) return false;
        for (Id i = 0; i < args.count; ++i)
            if (ImplicitRank(store, args.types[i], candidate.types[i]) == Rank::Impossible) return false;
        return true;
    }

    auto Better(Store& store, const Signature& a, const Signature& b, const Signature& args) noexcept -> bool
    {
        if (!args.method_const && a.method_const && !b.method_const) return false;
        bool strict = !args.method_const && !a.method_const && b.method_const;
        if (args.ref == RefQualifier::Rvalue && a.ref != b.ref && a.ref != RefQualifier::Unqualified
            && b.ref != RefQualifier::Unqualified)
        {
            if (a.ref == RefQualifier::Lvalue) return false;
            strict = true;
        }
        for (Id i = 0; i < args.count; ++i)
        {
            Conversion x{};
            Conversion y{};
            auto left = x.Select(store, args.types[i], a.types[i]);
            auto right = y.Select(store, args.types[i], b.types[i]);
            if (left == Rank::User && right == Rank::User)
            {
                if (!x.ambiguous && !y.ambiguous && x.function_id == y.function_id)
                {
                    if (x.after > y.after) return false;
                    if (x.after < y.after) strict = true;
                }
                continue;
            }
            if (left == right && GetReference(a.types[i]) && GetReference(b.types[i])
                && GetObject(a.types[i]) == GetObject(b.types[i]))
            {
                if (Lref(a.types[i]) != Lref(b.types[i]) && !Lref(args.types[i]))
                {
                    if (Lref(a.types[i])) return false;
                    strict = true;
                }
                else if (Constant(a.types[i]) != Constant(b.types[i]))
                {
                    if (Constant(a.types[i])) return false;
                    strict = true;
                }
            }
            if (left == Rank::Conversion && right == Rank::Conversion && GetRecord(args.types[i]))
            {
                Type x = a.types[i];
                Type y = b.types[i];
                if (GetRecord(x) && GetRecord(y) && RecordId(x) != RecordId(y)
                    && RecordId(x) < store.symbol_count && RecordId(y) < store.symbol_count)
                {
                    Id first = store.symbols[RecordId(x)].members;
                    Id second = store.symbols[RecordId(y)].members;
                    if (store.Paths(second, first, false)) return false;
                    if (store.Paths(first, second, false)) strict = true;
                }
                if (Pointer(x) && Pointer(y))
                {
                    if (Base(x) == Type::Void && GetRecord(y)) return false;
                    if (GetRecord(x) && Base(y) == Type::Void) strict = true;
                }
            }
            if (left == Rank::Conversion && right == Rank::Conversion && Pointer(args.types[i]))
            {
                if (GetObject(a.types[i]) == Type::Bool && Pointer(b.types[i])) return false;
                if (Pointer(a.types[i]) && GetObject(b.types[i]) == Type::Bool) strict = true;
            }
            if (left == Rank::Exact && right == Rank::Exact && Pointer(a.types[i]) && Pointer(b.types[i])
                && GetObject(a.types[i]) != GetObject(b.types[i]))
            {
                if (Compatible(GetObject(b.types[i]), GetObject(a.types[i]))) return false;
                if (Compatible(GetObject(a.types[i]), GetObject(b.types[i]))) strict = true;
            }
            if (left > right) return false;
            if (left < right) strict = true;
        }
        if (strict || (!a.generic && b.generic)) return true;
        if (a.count != b.count || !a.generic || !b.generic || a.constraint == none || b.constraint != none) return false;
        for (Id i = 0; i < args.count; ++i)
            if (a.types[i] != b.types[i]) return false;
        return true;
    }

    auto Better(const Signature& a, const Signature& b, const Signature& args) noexcept -> bool
    {
        Store store{};
        return Better(store, a, b, args);
    }

    // Satisfaction belongs to one call, including calls nested inside a requirement.
    struct Candidates
    {
        Id accepted[64];
        Id count = 0;

        auto Allows(const Store& s, Id id) const noexcept -> bool
        {
            if (s.signatures[s.symbols[id].signature].constraint == none) return true;
            for (Id i = 0; i < count; ++i)
                if (accepted[i] == id) return true;
            return false;
        }
    };

    auto SelectCall(Store& store, Id head, Id begin, Id end, const Signature& args, Type supplied,
                     Id receiver, bool implicit, const Candidates& candidates) noexcept -> Value
    {
        if (head >= store.symbol_count) return Value{};
        if (store.symbols[head].kind != NameKind::Function)
        {
            store.Report(Code::ExpressionNotCallable, begin, end, head, store.symbols[head].type);
            return Value{};
        }
        Id winner = none;
        Type selected = Type::Invalid;
        Signature best{};
        for (Id i = head; i != none; i = store.NextCandidate(i, begin))
        {
            if (!store.Step()) return Value{};
            if (!candidates.Allows(store, i) || (implicit && store.symbols[i].explicit_specifier)) continue;
            Signature sig{};
            Type argument = Type::Invalid;
            if (!Specialize(store, store.signatures[store.symbols[i].signature], args, sig, argument, supplied) || !Viable(store, sig, args)) continue;
            if (winner == none || Better(store, sig, best, args))
            {
                best = sig;
                winner = i;
                selected = argument;
            }
        }
        if (winner == none)
        {
            store.Report(Code::OverloadNoViableFunction, begin, end, head);
            return Value{};
        }
        // A tournament alone cannot distinguish incomparable conversions.
        const auto& chosen = store.symbols[winner];
        for (Id i = head; i != none; i = store.NextCandidate(i, begin))
        {
            if (!store.Step()) return Value{};
            if (i == winner) continue;
            if (!candidates.Allows(store, i) || (implicit && store.symbols[i].explicit_specifier)) continue;
            Signature sig{};
            Type argument = Type::Invalid;
            if (!Specialize(store, store.signatures[store.symbols[i].signature], args, sig, argument, supplied)) continue;
            if (Viable(store, sig, args) && !Better(store, best, sig, args))
            {
                store.Report(Code::OverloadAmbiguousCall, begin, end, winner);
                return Value{};
            }
        }
        // Access and ambiguity are checked after ranking the complete overload set.
        if (!store.Accessible(winner, receiver, begin, end)) return Value{};
        for (Id i = 0; i < args.count; ++i)
        {
            Conversion sequence{};
            sequence.Select(store, args.types[i], best.types[i]);
            if (!sequence.Apply(store, args.types[i], best.types[i], begin, end)) return Value{};
        }
        if (Base(chosen.type) == Type::Auto)
        {
            store.Report(Code::TypeSystemAutoDeductionFailed, begin, end, winner);
            return Value{};
        }
        if (chosen.deleted)
        {
            store.Report(Code::OverloadDeletedFunction, begin, end, winner);
            return Value{};
        }
        Type result = chosen.type;
        if (best.generic)
        {
            result = ReplaceParameter(result, selected);
            if (result == Type::Invalid)
            {
                store.Report(Code::TemplateDeductionFailed, begin, end, winner);
                return Value{};
            }
            if (!store.probing && Instance(store, winner, selected, result, begin) == none) return Value{};
        }
        store.Refer(begin, end, winner);
        if (store.status != Status::Limit)
        {
            auto& ref = store.references[store.reference_count - 1];
            ref.type = result;
            ref.throwing_default = (best.throwing_defaults >> args.count) != 0;
        }
        return Value{GetObject(result), winner, Lref(result), Constant(result), false, Rref(result)};
    }

    auto ResolveCall(Store& store, Id head, Id begin, Id end, const Signature& args, Type supplied = Type::Invalid,
                      Id receiver = none, bool implicit = false) noexcept -> Value
    {
        Candidates candidates{};
        return SelectCall(store, head, begin, end, args, supplied, receiver, implicit, candidates);
    }
}
