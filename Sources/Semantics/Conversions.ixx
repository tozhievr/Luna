/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Scope;

export namespace luna::sema
{
    // Standard conversion, at most one user-defined step, standard conversion.
    // Selection is side-effect free except for the shared traversal budget.
    struct Conversion
    {
        Rank rank = Rank::Impossible;
        Rank before = Rank::Impossible;
        Rank after = Rank::Impossible;
        Id function_id = none;
        bool ambiguous = false;

        auto Consider(Store& s, Id id, Type source, Rank first, Rank last) noexcept -> void
        {
            if (first == Rank::Impossible || last == Rank::Impossible || id == function_id) return;
            if (function_id != none)
            {
                const auto& a = s.symbols[id];
                const auto& b = s.symbols[function_id];
                const auto& x = s.signatures[a.signature];
                const auto& y = s.signatures[b.signature];
                if (a.conversion_function && b.conversion_function && a.scope != b.scope && a.type == b.type
                    && s.Paths(b.scope, a.scope, false)) return;
                if (first > before) return;
                if (first == before)
                {
                    bool prefer = false;
                    if (!a.conversion_function && !b.conversion_function)
                    {
                        Type left = x.types[0];
                        Type right = y.types[0];
                        if (GetReference(left) && GetReference(right) && GetObject(left) == GetObject(right))
                        {
                            if (!Lref(source) && Lref(left) != Lref(right))
                            {
                                if (Lref(left)) return;
                                prefer = true;
                            }
                            else if (Constant(left) != Constant(right))
                            {
                                if (Constant(left)) return;
                                prefer = true;
                            }
                        }
                    }
                    if (a.conversion_function && b.conversion_function && !Lref(source)
                        && x.ref != y.ref && x.ref != RefQualifier::Unqualified && y.ref != RefQualifier::Unqualified)
                    {
                        if (x.ref == RefQualifier::Lvalue) return;
                        prefer = true;
                    }
                    if (!prefer && last > after) return;
                    if (!prefer && last == after)
                    {
                        ambiguous = true;
                        return;
                    }
                }
            }
            function_id = id;
            before = first;
            after = last;
            rank = Rank::User;
            ambiguous = false;
        }

        auto CollectMembers(Store& s, Id scope, Type source, Type target, bool direct, Id level) noexcept -> void
        {
            if (scope >= s.scope_count || !s.Step()) return;
            if (level == 64)
            {
                s.status = Status::Limit;
                return;
            }
            for (Id i = s.scopes[scope].first_conversion; i != none && s.Step(); i = s.symbols[i].next_conversion)
            {
                const auto& fn = s.symbols[i];
                const auto& sig = s.signatures[fn.signature];
                if (!sig.AcceptsObject(Constant(source), Lref(source))) continue;
                if (fn.explicit_specifier && (!direct || GetObject(fn.type) != GetObject(target))) continue;
                if (fn.type == Type::Void) continue;
                Rank last = s.Convert(fn.type, target, false);
                if (target == Type::Auto && (!GetRecord(fn.type) || Pointer(fn.type)) && !GetEnumeration(fn.type))
                    last = Rank::Exact;
                if (last == Rank::Impossible) continue;
                Rank first = !Constant(source) && sig.method_const ? Rank::Promotion : Rank::Exact;
                Consider(s, i, source, first, last);
            }
            for (Id i = s.scopes[scope].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
                CollectMembers(s, s.symbols[i].members, source, target, direct, level + 1);
        }

        auto Select(Store& s, Type source, Type target, bool direct = false) noexcept -> Rank
        {
            rank = s.Convert(source, target, false);
            if (rank != Rank::Impossible || GetObject(source) == Type::Void || GetObject(target) == Type::Void) return rank;
            bool from_class = GetRecord(source) && !Pointer(source) && RecordId(source) < s.symbol_count;
            bool to_class = GetRecord(target) && !Pointer(target) && RecordId(target) < s.symbol_count;
            if (from_class && to_class && GetObject(source) == GetObject(target)) return rank;
            if (from_class)
                CollectMembers(s, s.symbols[RecordId(source)].members, source, target, direct, 0);
            if (to_class && (!Lref(target) || Constant(target)))
            {
                const auto& owner = s.symbols[RecordId(target)];
                Id head = s.Local(owner.name, owner.members, none);
                for (Id i = head; i != none && s.Step(); i = s.symbols[i].overload)
                {
                    const auto& fn = s.symbols[i];
                    if (fn.kind != NameKind::Function || (!direct && fn.explicit_specifier)) continue;
                    const auto& sig = s.signatures[fn.signature];
                    if (sig.AcceptsCount(1)) Consider(s, i, source, s.Convert(source, sig.types[0], false), Rank::Exact);
                }
            }
            return rank;
        }

        auto Apply(Store& s, Type source, Type target, Id begin, Id end) const noexcept -> bool
        {
            if (rank == Rank::Impossible) return false;
            if (rank != Rank::User) return s.CheckBase(source, target, begin, end);
            if (ambiguous)
            {
                s.Report(Code::ConversionAmbiguousConversion, begin, end, function_id, source, target);
                return false;
            }
            const auto& fn = s.symbols[function_id];
            Id receiver = fn.conversion_function ? s.symbols[RecordId(source)].members : none;
            if (!s.Accessible(function_id, receiver, begin, end)) return false;
            if (fn.deleted)
            {
                s.Report(Code::ConversionDeletedConversion, begin, end, function_id, source, target);
                return false;
            }
            if (fn.conversion_function)
            {
                if (!s.CheckBase(source, s.symbols[s.scopes[fn.scope].owner].type, begin, end)) return false;
                if (!s.CheckBase(fn.type, target, begin, end)) return false;
            }
            else if (!s.CheckBase(source, s.signatures[fn.signature].types[0], begin, end)) return false;
            s.Refer(begin, end, function_id);
            if (!fn.conversion_function && s.status != Status::Limit)
                s.references[s.reference_count - 1].throwing_default = (s.signatures[fn.signature].throwing_defaults >> 1) != 0;
            return true;
        }
    };

    auto ImplicitRank(Store& s, Type source, Type target) noexcept -> Rank
    {
        Conversion sequence{};
        return sequence.Select(s, source, target);
    }

    // A selected but inaccessible, deleted or ambiguous sequence has its own
    // diagnostic. Only absence of a sequence needs the caller's context.
    auto Converted(Store& s, Type source, Type target, Id begin, Id end, bool direct = false) noexcept -> bool
    {
        Conversion sequence{};
        if (sequence.Select(s, source, target, direct) == Rank::Impossible) return false;
        sequence.Apply(s, source, target, begin, end);
        return true;
    }
}
