/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Objects;

export namespace luna::native
{
    // Internal scalar calls use one machine word per argument. Move the
    // exact bits into XMM registers only around floating-point operations.
    auto RealResult(Workspace& w, Id type) noexcept -> void
    {
        Emit(w, 0xc07e0f4866ull, 5);
        if (type == Float) Normalize(w, Float);
    }

    auto Cast(Workspace& w, Id from, Id to) noexcept -> void
    {
        if (from == LongDouble) from = Double;
        if (to == LongDouble) to = Double;
        if (from == to || to == VoidType) return;
        if (Floating(from))
        {
            Emit(w, 0xc06e0f4866ull, 5);
            if (to == Boolean)
            {
                // Ignore the sign of zero. Every nonzero magnitude,
                // including either kind of NaN, converts to true.
                if (from == Double) Emit(w, 0xe0d148, 3);
                else Emit(w, 0xe0d1, 2);
                Normalize(w, Boolean);
            }
            else if (Floating(to))
            {
                Emit(w, from == Double ? 0xc05a0ff2 : 0xc05a0ff3, 4);
                RealResult(w, to);
            }
            else
            {
                Emit(w, from == Double ? 0xc02c0f48f2ull : 0xc02c0f48f3ull, 5);
                Normalize(w, to);
            }
        }
        else if (Floating(to))
        {
            Emit(w, to == Double ? 0xc02a0f48f2ull : 0xc02a0f48f3ull, 5);
            RealResult(w, to);
        }
        else Normalize(w, to);
    }

    auto CanContract(const Workspace& w, Id type) noexcept -> bool
    {
        return w.Optimization >= 2 && w.Contract && (w.Features & CpuFma)
            && (type == Float || type == Double);
    }

    auto TypedProduct(const Workspace& w, Id id, Id type) noexcept -> bool
    {
        const auto& node = w.Tree[id];
        return node.Op == '*' && node.TypeId == type && node.Third == type;
    }

    // In source order XMM0..2 contain either a,b,c or c,a,b. Subtracting
    // the product requires the negated multiply form of the instruction.
    auto FusedReal(Workspace& w, Id type, bool subtract, bool productFirst) noexcept -> void
    {
        Emit(w, type == Float ? 0x71e2c4 : 0xf1e2c4, 3);
        if (productFirst) One(w, subtract ? 0xab : 0xa9); // vf[msub|madd]213s[sd]
        else One(w, subtract ? 0xbd : 0xb9); // v[fnmadd|fmadd]231s[sd]
        One(w, 0xc2);
    }

    auto RealOperation(Workspace& w, Id op, Id type) noexcept -> void
    {
        if (type == LongDouble) type = Double;
        Emit(w, 0xc06e0f4866ull, 5);
        Emit(w, 0xc96e0f4866ull, 5);
        if (op == Equal || op == Different || op == '<' || op == '>'
            || op == AtMost || op == AtLeast)
        {
            // A comparison with an unordered operand sets CF, ZF and PF.
            // Reverse less-than tests so unsigned-above rejects unordered.
            if (type == Double) One(w, 0x66);
            Emit(w, (op == '<' || op == AtMost) ? 0xc82e0f : 0xc12e0f, 3);
            if (op == Equal || op == Different)
            {
                Emit(w, op == Equal ? 0xc0940f : 0xc0950f, 3);
                Emit(w, op == Equal ? 0xc19b0f : 0xc19a0f, 3);
                Emit(w, op == Equal ? 0xc820 : 0xc808, 2);
            }
            else Emit(w, (op == AtMost || op == AtLeast) ? 0xc0930f : 0xc0970f, 3);
            Emit(w, 0xc0b60f, 3);
            return;
        }
        Id code = 0;
        if (op == '+') code = 0x58;
        if (op == '-') code = 0x5c;
        if (op == '*') code = 0x59;
        if (op == '/') code = 0x5e;
        if (!code)
        {
            Fail(w, "unsupported floating-point operation");
            return;
        }
        One(w, type == Double ? 0xf2 : 0xf3);
        One(w, 0x0f);
        One(w, static_cast<Byte>(code));
        One(w, 0xc1);
        RealResult(w, type);
    }
}
