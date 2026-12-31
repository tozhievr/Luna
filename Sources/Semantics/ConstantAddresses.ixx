/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Expressions;

export namespace luna::sema
{
    // Zero denotes nullptr. The low word identifies a declaration, including
    // declaration zero. The high word is an element offset, never a host address.
    auto PointerOffset(Store& s, Bound address_value, Bound distance, bool subtract = false) noexcept -> Bound
    {
        if (!address_value.known || !distance.known) return Bound{};
        if (!distance.value) return address_value;
        Id id = static_cast<Id>(address_value.value) - 1;
        if (id >= s.symbol_count) return Bound{};
        const auto& item = s.symbols[id];
        if (distance.value < -2147483647 || distance.value > 2147483647) return Bound{};
        long long offset = (address_value.value >> 32) + (subtract ? -distance.value : distance.value);
        Id extent = item.extent ? item.extent : 1;
        if (offset < 0 || offset > extent || offset > 2147483647) return Bound{};
        return Bound{(offset << 32) + id + 1, true};
    }

    auto PointerArgument(Expressions& e, Cursor c, bool address_of = false) noexcept -> Bound
    {
        auto& s = e.store;
        while (s.Step())
        {
            auto kind = e.GetKind(c);
            Id n = e.tree.nodes[c.id].count;
            if (kind == Kind::PointerLiteral && !address_of) return Bound{0, true};
            if (kind == Kind::IdExpression)
            {
                for (Id i = s.reference_count; i && s.Step(); --i)
                {
                    const auto& use = s.references[i - 1];
                    if (use.end != e.End(c) || use.begin < c.begin) continue;
                    Id id = address_of ? StorageId(s, use.symbol) : use.symbol;
                    if (id == none) return Bound{};
                    const auto& item = s.symbols[id];
                    if (id != use.symbol && GetObject(s.symbols[use.symbol].type) != GetObject(item.type)) return Bound{};
                    if (!address_of && Indirect(item.type) && item.has_constant)
                        return Bound{item.constant_value, true};
                    if (item.kind != NameKind::Variable || (!address_of && !item.extent)
                        || GetReference(item.type) || item.rank > 1 || item.scope >= s.scope_count
                        || (item.scope != 0 && !s.scopes[item.scope].named)) return Bound{};
                    return Bound{static_cast<long long>(id) + 1, true};
                }
                break;
            }
            if (!address_of && kind == Kind::UnaryExpression && n == 2 && e.Is(e.Child(c, 0), text("&")))
            {
                address_of = true;
                c = e.Child(c, 1);
                continue;
            }
            if (address_of && kind == Kind::UnaryExpression && n == 2 && e.Is(e.Child(c, 0), text("*")))
            {
                address_of = false;
                c = e.Child(c, 1);
                continue;
            }
            if (kind == Kind::ConditionalExpression && n == 5)
            {
                auto test = FoldBound(s, e.tree, e.Child(c, 0));
                if (!test.known) return Bound{};
                c = e.Child(c, test.value ? 2 : 4);
                continue;
            }
            if (address_of && kind == Kind::SubscriptExpression && n == 4)
                return PointerOffset(s, PointerArgument(e, e.Child(c, 0)), FoldBound(s, e.tree, e.Child(c, 2)));
            if (!address_of && kind == Kind::AdditiveExpression && n == 3)
            {
                // A named pointer constant can also be folded to its encoded
                // value. Identify the address before folding the integer operand.
                Cursor left = e.Child(c, 0);
                Cursor right = e.Child(c, 2);
                auto base = PointerArgument(e, left);
                bool subtract = e.Is(e.Child(c, 1), text("-"));
                if (!base.known && !subtract)
                    return PointerOffset(s, PointerArgument(e, right), FoldBound(s, e.tree, left));
                auto distance = FoldBound(s, e.tree, right);
                return PointerOffset(s, base, distance, subtract);
            }
            if (!address_of && kind == Kind::PostfixExpression && n == 7 && e.Is(e.Child(c, 0), text("static_cast")))
                c = e.Child(c, 5);
            else if (n == 3 && e.Is(e.Child(c, 0), text("("))) c = e.Child(c, 1);
            else if (n == 1) c = e.Child(c, 0);
            else break;
        }
        return Bound{};
    }

}
