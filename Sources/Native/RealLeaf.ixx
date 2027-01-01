/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Registers;

export namespace luna::native
{
    auto RealRegister(Workspace& w, Id id) noexcept -> Id
    {
        if (LocalUse(w, id, w.Leaf.First)) return 0;
        if (LocalUse(w, id, w.Leaf.Second)) return 1;
        if (w.Leaf.Third && LocalUse(w, id, w.Leaf.Third)) return 2;
        return 8;
    }

    auto MoveReal(Workspace& w, Id destination, Id source) noexcept -> void
    {
        if (destination == source) return;
        Emit(w, 0x280f, 2); // movaps
        One(w, static_cast<Byte>(0xc0 + destination * 8 + source));
    }

    auto ScalarReal(Workspace& w, Id type, Id op, Id destination, Id source) noexcept -> void
    {
        One(w, type == Float ? 0xf3 : 0xf2);
        One(w, 0x0f);
        One(w, op == '+' ? 0x58 : op == '-' ? 0x5c : op == '*' ? 0x59 : 0x5e);
        One(w, static_cast<Byte>(0xc0 + destination * 8 + source));
    }

    // Homogeneous scalar arguments already arrive in XMM0..2. The expression
    // is the entire function, so each register is dead after its last use.
    auto RealLeaf(Workspace& w, Id type) noexcept -> bool
    {
        const auto& node = w.Tree[w.Leaf.Result];
        Id op = node.Op;
        if (node.Third != type || (op != '+' && op != '-' && op != '*' && op != '/')) return false;
        bool first = TypedProduct(w, node.Left, type);
        if ((op == '+' || op == '-') && (first || TypedProduct(w, node.Right, type)))
        {
            const auto& product = w.Tree[first ? node.Left : node.Right];
            Id a = RealRegister(w, product.Left);
            Id b = RealRegister(w, product.Right);
            Id c = RealRegister(w, first ? node.Right : node.Left);
            if (a >= 3 || b >= 3 || c >= 3) return false;
            if (CanContract(w, type))
            {
                // Choose the destructive operand so the result is in XMM0
                // whenever possible, without any extra register moves.
                Id dest = c;
                Id source = a;
                Id last = b;
                Id code = op == '+' ? 0xb9 : first ? 0xbb : 0xbd;
                if (c && (!a || !b))
                {
                    dest = 0;
                    source = a ? a : b;
                    last = c;
                    code -= 16;
                }
                Emit(w, 0xe2c4, 2);
                One(w, static_cast<Byte>((type == Float ? 0x79 : 0xf9) - source * 8));
                One(w, static_cast<Byte>(code));
                One(w, static_cast<Byte>(0xc0 + dest * 8 + last));
                MoveReal(w, 0, dest);
            }
            else
            {
                if (a == c)
                {
                    MoveReal(w, 3, a);
                    a = 3;
                }
                ScalarReal(w, type, '*', a, b);
                ScalarReal(w, type, op, first ? a : c, first ? c : a);
                MoveReal(w, 0, first ? a : c);
            }
            return true;
        }
        Id a = RealRegister(w, node.Left);
        Id b = RealRegister(w, node.Right);
        if (a >= 3 || b >= 3) return false;
        ScalarReal(w, type, op, a, b);
        MoveReal(w, 0, a);
        return true;
    }
}
