/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Requirements;
export import Semantics.Special;

export namespace luna::sema
{
    template <class Context>
    auto NoexceptExpression(Context& e, Cursor c) noexcept -> Value
    {
        auto& s = e.store;
        if (e.tree.nodes[c.id].count != 4) return e.Unsupported();
        // The operand is checked, but it cannot mutate bindings or enqueue
        // specializations. Nested noexcept operands do not contribute calls.
        Id start = s.reference_count;
        Id errors = s.issue_count;
        ++s.probing;
        auto operand = e.Evaluate(e.Child(c, 2));
        --s.probing;
        if (operand.type == Type::Invalid || errors != s.issue_count || !s.Step()) return Value{};
        bool safe = NonthrowingCalls(s, start);
        if (GetRecord(operand.type) && !Pointer(operand.type) && !operand.lvalue && !operand.xvalue)
        {
            safe = safe && NonthrowingDestructor(s, operand.type);
            // Empty aggregate initialization has no constructor reference.
            // An ordinary call returning the same class constructs no extra object.
            Cursor expr = e.Child(c, 2);
            while (e.tree.nodes[expr.id].count == 1 && s.Step()) expr = e.Child(expr, 0);
            if (safe && e.GetKind(expr) == Kind::TypeConversionExpression)
            {
                Id count = e.tree.nodes[expr.id].count;
                const auto& owner = s.symbols[RecordId(operand.type)];
                if ((count == 3 || (count == 2 && e.tree.nodes[e.Child(expr, 1).id].count == 2))
                    && s.Local(owner.name, owner.members, none) == none)
                    safe = e.DefaultedException(owner.members, true, false, false, 0, count == 2);
            }
        }
        s.reference_count = start;
        Type key = s.InternValue(Type::Bool, safe ? 1 : 0);
        if (key == Type::Invalid) return Value{};
        s.Refer(c.begin, e.End(c), RecordId(key));
        return Value{Type::Bool};
    }

}
