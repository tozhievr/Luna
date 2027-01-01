/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Suspension;

export namespace luna::native
{
    // Only simple frame objects have an address independent of runtime
    // evaluation. References, aligned spills and aggregates retain their
    // usual address calculation and initialization paths.
    auto ScalarSlot(Workspace& w, Id id) noexcept -> Id
    {
        const auto& expr = w.Tree[id];
        if (expr.Op != VariableNode || !(expr.Flags & LValue)) return 0;
        const auto& item = w.Names[expr.Left];
        if (item.Kind != Local || item.TypeId != expr.TypeId || item.Offset >> 24) return 0;
        const auto& shape = w.Shapes[item.TypeId];
        if (shape.Kind == RecordType || shape.Kind == ArrayType ||
            shape.Kind == ReferenceType || shape.Kind == FunctionType) return 0;
        if (shape.Size == 1 || shape.Size == 2 || shape.Size == 4 || shape.Size == 8)
            return item.Offset;
        return 0;
    }

    // ModR/M reg=0, r/m=RBP. A signed disp8 covers the first 128 bytes.
    auto FrameOperand(Workspace& w, Id slot) noexcept -> void
    {
        One(w, slot <= 128 ? 0x45 : 0x85);
        Emit(w, 0u - slot, slot <= 128 ? 1 : 4);
    }

    auto FrameLoad(Workspace& w, Id type, Id slot) noexcept -> void
    {
        Id size = w.Shapes[type].Size;
        bool sign = IsSigned(w, type);
        if (size == 8) Emit(w, 0x8b48, 2);
        else if (size == 4)
        {
            if (sign) Emit(w, 0x6348, 2);
            else One(w, 0x8b);
        }
        else
        {
            if (sign) One(w, 0x48);
            if (size == 2) Emit(w, sign ? 0xbf0f : 0xb70f, 2);
            else Emit(w, sign ? 0xbe0f : 0xb60f, 2);
        }
        FrameOperand(w, slot);
    }

    auto FrameStore(Workspace& w, Id type, Id slot) noexcept -> void
    {
        Id size = w.Shapes[type].Size;
        if (size == 2) One(w, 0x66);
        if (size == 8) One(w, 0x48);
        One(w, size == 1 ? 0x88 : 0x89);
        FrameOperand(w, slot);
    }

    auto ComparisonOp(Id op) noexcept -> bool
    {
        return op == Equal || op == Different || op == '<' || op == '>' ||
               op == AtMost || op == AtLeast;
    }

    auto MemoryRight(Workspace& w, Id op, Id slot, bool wide) noexcept -> bool
    {
        Id code = 0;
        if (op == '+') code = 0x03;
        else if (op == '-') code = 0x2b;
        else if (op == '*') code = 0xaf0f;
        else if (op == '&') code = 0x23;
        else if (op == '|') code = 0x0b;
        else if (op == '^') code = 0x33;
        else if (ComparisonOp(op)) code = 0x3b;
        else return false;
        if (wide) One(w, 0x48);
        Emit(w, code, code > 255 ? 2 : 1);
        FrameOperand(w, slot);
        return true;
    }

    auto ImmediateRight(Workspace& w, Id op, Word value, bool wide, bool sign) noexcept -> bool
    {
        // Unsigned quotient and remainder need no division when the
        // divisor is a power of two. Signed division rounds toward zero.
        if ((op == '/' || op == '%') && !sign && value && !(value & (value - 1)))
        {
            if (op == '%')
            {
                op = '&';
                --value;
            }
            else
            {
                Id count = 0;
                while (value > 1)
                {
                    value >>= 1;
                    ++count;
                }
                value = count;
                op = ShiftRight;
            }
        }
        if (op == ShiftLeft || op == ShiftRight)
        {
            if (value >= (wide ? 64u : 32u)) return false;
            if (wide) One(w, 0x48);
            One(w, 0xc1);
            One(w, op == ShiftLeft ? 0xe0 : sign ? 0xf8 : 0xe8);
            One(w, static_cast<Byte>(value));
            return true;
        }

        // x86-64 sign-extends imm32 for 64-bit operations. In particular
        // 0x00000000ffffffff needs a register, while -1 fits even imm8.
        if (wide && Truncate(w, value, Int) != value) return false;
        bool small = Truncate(w, value, Char) == value;
        if (op == '*')
        {
            if (wide) One(w, 0x48);
            One(w, small ? 0x6b : 0x69);
            One(w, 0xc0);
            Emit(w, value, small ? 1 : 4);
            return true;
        }
        Id group = 0;
        if (op == '+') group = 0;
        else if (op == '|') group = 1;
        else if (op == '&') group = 4;
        else if (op == '-') group = 5;
        else if (op == '^') group = 6;
        else if (ComparisonOp(op)) group = 7;
        else return false;
        if (wide) One(w, 0x48);
        if (small)
        {
            One(w, 0x83);
            One(w, static_cast<Byte>(0xc0 | (group << 3)));
            One(w, static_cast<Byte>(value));
        }
        else
        {
            One(w, static_cast<Byte>(0x05 | (group << 3)));
            Emit(w, value, 4);
        }
        return true;
    }

    // RAX already contains the converted left operand. Never skip
    // evaluation of a right operand with side effects or a conversion.
    auto DirectRight(Workspace& w, const Node& node) noexcept -> bool
    {
        Id type = MachineType(w, node.Third);
        if (type != Int && type != UInt && type != Long && type != ULong) return false;
        bool wide = type == Long || type == ULong;
        bool sign = type == Int || type == Long;
        const auto& right = w.Tree[node.Right];
        if (right.Op == ImmediateNode && !Floating(right.TypeId))
        {
            Word value = Truncate(w, right.Value, type);
            if (!ImmediateRight(w, node.Op, value, wide, sign)) return false;
        }
        else
        {
            if (MachineType(w, right.TypeId) != type) return false;
            Id slot = ScalarSlot(w, node.Right);
            if (!slot || !MemoryRight(w, node.Op, slot, wide)) return false;
        }
        // A write to EAX has already zero-extended an unsigned result.
        if (node.TypeId == Boolean) SetCondition(w, node.Op, sign);
        else if (MachineType(w, node.TypeId) == Int) Normalize(w, Int);
        return true;
    }
}
