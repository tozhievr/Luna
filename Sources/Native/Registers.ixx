/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Wide;

export namespace luna::native
{
    auto LocalUse(Workspace& w, Id id, Id symbol) noexcept -> bool
    {
        return w.Tree[id].Op == VariableNode && w.Tree[id].Left == symbol;
    }

    // RDI and RSI stay live. Each right subtree borrows one more volatile register.
    auto Scratch(Id depth) noexcept -> Id
    {
        if (!depth) return 0;
        if (depth == 1) return 2;
        return 6 + depth;
    }

    auto RegisterOp(Workspace& w, Id op, Id target, Id source) noexcept -> void
    {
        One(w, static_cast<Byte>(0x48 + (target >> 3) * 4 + (source >> 3)));
        Emit(w, op, op > 255 ? 2 : 1);
        One(w, static_cast<Byte>(0xc0 + (target & 7) * 8 + (source & 7)));
    }

    auto ArgumentRegister(Workspace& w, Id id) noexcept -> Id
    {
        if (LocalUse(w, id, w.Leaf.First)) return 7;
        if (LocalUse(w, id, w.Leaf.Second)) return 6;
        return 0;
    }

    // A single basic block of pure unsigned expressions. Each definition has
    // one value number. Input registers may be overwritten after the last use.
    struct Definition
    {
        Id Op;
        Id Left;
        Id Right;
        Id Literal;
        Id Uses;
        Id Height;
        Id Register;
        bool Ready;
    };

    struct RegisterBlock
    {
        Definition Values[65];
        Id Count;
        Id Busy;
    };

    auto NumberExpression(Workspace& w, RegisterBlock& block, Id id, Id budget) noexcept -> Id
    {
        if (!budget) return 0;
        Id arg = ArgumentRegister(w, id);
        if (arg) return arg == 7 ? 1 : 2;
        const auto& node = w.Tree[id];
        Id op = node.Op;
        if (MachineType(w, node.TypeId) != ULong || (op != '+' && op != '-' && op != '*' &&
            op != '&' && op != '|' && op != '^')) return 0;
        Id a = NumberExpression(w, block, node.Left, budget - 1);
        if (!a) return 0;
        Id b = 0;
        Id literal = 0;
        const auto& right = w.Tree[node.Right];
        if (right.Op == ImmediateNode && right.TypeId >= Char && right.TypeId <= ULong
            && right.Value <= 0x7fffffff)
        {
            literal = static_cast<Id>(right.Value);
            // Keep the existing shift/add and scaled-address selector.
            if (op == '*' && (literal < 128 || !(literal & (literal + 1)) ||
                !((literal - 1) & (literal - 2)))) return 0;
        }
        else
        {
            b = NumberExpression(w, block, node.Right, budget - 1);
            if (!b) return 0;
        }
        for (Id i = 3; i <= block.Count; ++i)
        {
            const auto& previous = block.Values[i];
            if (previous.Op != op || previous.Literal != literal) continue;
            if (previous.Left == a && previous.Right == b) return i;
            if (op != '-' && previous.Left == b && previous.Right == a) return i;
        }
        if (block.Count == 64) return 0;
        auto& value = block.Values[++block.Count];
        value.Op = op;
        value.Left = a;
        value.Right = b;
        value.Literal = literal;
        ++block.Values[a].Uses;
        if (b) ++block.Values[b].Uses;
        return block.Count;
    }

    auto FreeRegister(RegisterBlock& block) noexcept -> Id
    {
        for (Id i = 0; i < 6; ++i)
        {
            Id reg = Scratch(i);
            if (!(block.Busy & (1u << reg))) return reg;
        }
        return 16;
    }

    auto IssueValue(Workspace& w, RegisterBlock& block, Id index) noexcept -> bool
    {
        auto& value = block.Values[index];
        auto& left = block.Values[value.Left];
        auto& right = block.Values[value.Right];
        Id a = left.Register;
        Id b = right.Register;
        Id op = value.Op;
        if (!--left.Uses) block.Busy &= ~(1u << a);
        if (value.Right && !--right.Uses) block.Busy &= ~(1u << b);
        if (value.Right && op != '-' && !right.Uses && (left.Uses || b == 0))
        {
            Id tmp = a;
            a = b;
            b = tmp;
        }
        Id dst = FreeRegister(block);
        bool separate = !value.Right && (op == '*' || (op == '&' &&
            (value.Literal == 255 || value.Literal == 65535)));
        if ((!separate || dst == 16) && !(block.Busy & (1u << a)) && index != block.Count) dst = a;
        if (index == block.Count) dst = 0;
        if (dst == 16) return false;
        Id imm = value.Literal;
        if (!value.Right && op == '*')
        {
            RegisterOp(w, 0x69, dst, a);
            Emit(w, imm, 4);
        }
        else if (!value.Right && op == '&' && (imm == 255 || imm == 65535))
            RegisterOp(w, imm == 255 ? 0xb60f : 0xb70f, dst, a);
        else if (value.Right && op == '+' && dst != a && dst < 8 && a < 8 && b < 8)
        {
            Emit(w, 0x8d48, 2);
            One(w, static_cast<Byte>(4 + 8 * dst));
            One(w, static_cast<Byte>(8 * a + b));
        }
        else
        {
            // A two-address instruction must not overwrite its second input.
            if (dst != a && value.Right && dst == b) return false;
            if (dst != a) RegisterOp(w, 0x8b, dst, a);
            if (value.Right)
            {
                Id instruction = op == '+' ? 3 : op == '-' ? 0x2b : op == '*' ? 0xaf0f :
                    op == '&' ? 0x23 : op == '|' ? 0x0b : 0x33;
                RegisterOp(w, instruction, dst, b);
            }
            else
            {
                Id ext = op == '+' ? 0 : op == '|' ? 1 : op == '&' ? 4 : op == '-' ? 5 : 6;
                RegisterOp(w, imm < 128 ? 0x83 : 0x81, ext, dst);
                Emit(w, imm, imm < 128 ? 1 : 4);
            }
        }
        value.Register = dst;
        value.Ready = true;
        block.Busy |= 1u << dst;
        return true;
    }

    struct LinearTerms
    {
        Word X;
        Word Y;
        Word Bias;
    };

    // Distribute literal scales over additions in the unsigned 64-bit ring.
    auto CollectTerms(Workspace& w, Id id, Word scale, LinearTerms& terms, Id budget) noexcept -> bool
    {
        if (!budget) return false;
        const auto& value = w.Tree[id];
        Id arg = ArgumentRegister(w, id);
        if (arg == 7) terms.X += scale;
        else if (arg == 6) terms.Y += scale;
        else if (value.Op == ImmediateNode && value.TypeId >= Char && value.TypeId <= ULong)
            terms.Bias += value.Value * scale;
        else if (MachineType(w, value.TypeId) != ULong) return false;
        else if (value.Op == '+' || value.Op == '-')
        {
            if (!CollectTerms(w, value.Left, scale, terms, budget - 1)) return false;
            return CollectTerms(w, value.Right, value.Op == '+' ? scale : 0 - scale, terms, budget - 1);
        }
        else if (value.Op == '*')
        {
            const auto& factor = w.Tree[value.Right];
            if (factor.Op != ImmediateNode || factor.TypeId < Char || factor.TypeId > ULong) return false;
            return CollectTerms(w, value.Left, scale * factor.Value, terms, budget - 1);
        }
        else return false;
        return true;
    }

    auto ParallelProducts(Workspace& w, Id root) noexcept -> bool
    {
        LinearTerms terms{};
        if (!w.Optimization || !CollectTerms(w, root, 1, terms, 32)) return false;
        if (terms.X < 2 || terms.Y < 2 || terms.X > 127 || terms.Y > 127 || terms.Bias > 127) return false;
        RegisterOp(w, 0x6b, 0, 7);
        One(w, static_cast<Byte>(terms.X));
        RegisterOp(w, 0x6b, 2, 6);
        One(w, static_cast<Byte>(terms.Y));
        Emit(w, 0x10448d48, 4); // lea rax,[rax+rdx+bias]
        One(w, static_cast<Byte>(terms.Bias));
        return true;
    }

    auto ScheduleExpression(Workspace& w, Id root) noexcept -> bool
    {
        RegisterBlock block{};
        block.Count = 2;
        block.Values[1].Register = 7;
        block.Values[2].Register = 6;
        block.Values[1].Ready = true;
        block.Values[2].Ready = true;
        block.Busy = 0xc0;
        if (NumberExpression(w, block, root, 32) < 3) return false;
        // Reverse topological order gives the remaining latency to the return.
        for (Id i = block.Count; i > 2; --i)
        {
            auto& v = block.Values[i];
            v.Height += v.Op == '*' ? 3 : 1;
            auto& a = block.Values[v.Left];
            auto& b = block.Values[v.Right];
            if (a.Height < v.Height) a.Height = v.Height;
            if (v.Right && b.Height < v.Height) b.Height = v.Height;
        }
        for (Id step = 3; step <= block.Count; ++step)
        {
            Id selected = 0;
            for (Id i = 3; i <= block.Count; ++i)
            {
                const auto& v = block.Values[i];
                if (v.Ready || !block.Values[v.Left].Ready || (v.Right && !block.Values[v.Right].Ready)) continue;
                if (!selected || block.Values[selected].Height < v.Height) selected = i;
            }
            if (!selected || !IssueValue(w, block, selected)) return false;
        }
        return true;
    }
}
