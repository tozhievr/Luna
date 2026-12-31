/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Expressions;
import Semantics.IntegerRange;

export namespace luna::sema
{
    struct Enumeration
    {
        Type underlying = Type::Int;
        long long next = 0;

        auto Fits(long long value) const noexcept -> bool
        {
            return FitsInteger(underlying, value);
        }

        auto Entries(Expressions& e, Cursor c) noexcept -> void
        {
            if (!e.store.Step()) return;
            auto count = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::EnumeratorList)
            {
                for (Id i = 0; i < count; i += 2) Entries(e, e.Child(c, i));
                return;
            }
            if (e.GetKind(c) != Kind::EnumeratorDefinition || (count != 1 && count != 3))
            {
                e.store.Unsupported();
                return;
            }
            Cursor name = e.Child(c, 0);
            auto& s = e.store;
            Id old = s.Local(e.tree.Spelling(name), s.current, name.begin);
            if (old != none)
            {
                s.Report(Code::EnumDuplicateEnumerator, name.begin, e.End(name), old);
                return;
            }
            if (count == 3)
            {
                auto expr = e.Child(c, 2);
                auto value = e.Evaluate(expr);
                if (value.type == Type::Invalid) return;
                auto folded = FoldBound(s, e.tree, expr);
                if (!Integral(value.type) || !folded.known)
                {
                    e.Problem(Code::EnumInvalidEnumeratorValue, expr);
                    return;
                }
                next = folded.value;
            }
            if (!Fits(next))
            {
                e.Problem(Code::EnumEnumeratorOutOfRange, name);
                return;
            }
            Id id = Declare(s, e.tree.Spelling(name), name.begin, underlying, NameKind::Enumerator, true);
            if (id == none) return;
            s.symbols[id].has_constant = true;
            s.symbols[id].constant_value = next++;
        }

        auto Define(Expressions& e, Cursor c) noexcept -> void
        {
            auto head = e.Child(c, 0);
            auto count = e.tree.nodes[head.id].count;
            if (count < 2 || count > 3 || e.tree.nodes[e.Child(head, 0).id].count != 2
                || e.GetKind(e.Child(head, 1)) != Kind::EnumHeadName)
            {
                e.store.Unsupported();
                return;
            }
            if (count == 3)
            {
                auto base = e.Child(head, 2);
                Specifiers spec{};
                if (!spec.Read(e, e.Child(base, 1)) || !Integral(spec.type))
                {
                    e.Problem(Code::EnumInvalidUnderlyingType, base);
                    return;
                }
                underlying = spec.type;
            }
            auto& s = e.store;
            Cursor name = e.Child(head, 1);
            Type type = EnumType(s.symbol_count);
            Id id = Declare(s, e.tree.Spelling(name), name.begin, type, NameKind::Type);
            if (id == none || !s.Enter(name.begin, e.End(c))) return;
            s.symbols[id].members = s.current;
            s.symbols[id].element_type = underlying;
            if (e.tree.nodes[c.id].count > 3) Entries(e, e.Child(c, 2));
            // Before the closing brace enumerators have their fixed underlying type.
            for (Id i = s.scopes[s.current].head; i != none; i = s.symbols[i].previous)
                s.symbols[i].type = type;
            s.Leave();
        }
    };
}
