/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.RealLeaf;

export namespace luna::native
{
    // For a factor 2^k +/- 1 the shift and add have a shorter dependency
    // chain than IMUL on the target. The temporary must be dead at entry.
    auto ShiftProduct(Workspace& w, Id reg, Id temp, Word factor) noexcept -> bool
    {
        if (!w.Optimization || factor < 15 || factor > 0x7fffffff) return false;
        Word power = 16;
        Id shift = 4;
        while (power + 1 < factor)
        {
            ++shift;
            power <<= 1;
        }
        if (factor != power + 1 && factor != power - 1) return false;
        RegisterOp(w, 0x8b, temp, reg);
        RegisterOp(w, 0xc1, 4, reg);
        One(w, static_cast<Byte>(shift));
        RegisterOp(w, factor > power ? 3 : 0x2b, reg, temp);
        return true;
    }

    auto Scalar(Workspace& w, Id id, Id depth, Id budget) noexcept -> bool
    {
        if (depth > 5 || !budget) return false;
        const auto& node = w.Tree[id];
        Id reg = Scratch(depth);
        Id arg = ArgumentRegister(w, id);
        if (arg)
        {
            RegisterOp(w, 0x8b, reg, arg);
            return true;
        }
        if (node.Op == ImmediateNode && node.Value <= 0x7fffffff &&
            node.TypeId >= Char && node.TypeId <= ULong)
        {
            if (reg >= 8) One(w, 0x41);
            One(w, static_cast<Byte>(0xb8 + (reg & 7)));
            Emit(w, node.Value, 4);
            return true;
        }
        if (MachineType(w, node.TypeId) != ULong) return false;
        Id op = node.Op;
        if (op == '?')
        {
            const auto& test = w.Tree[node.Left];
            if ((test.Op != '<' && test.Op != '>') || MachineType(w, test.Third) != ULong) return false;
            Id a = ArgumentRegister(w, test.Left);
            Id b = ArgumentRegister(w, test.Right);
            Id yes = ArgumentRegister(w, node.Right);
            Id no = ArgumentRegister(w, node.Third);
            if (!a || !b || !yes || !no) return false;
            RegisterOp(w, 0x3b, a, b);
            RegisterOp(w, 0x8b, reg, no);
            RegisterOp(w, test.Op == '<' ? 0x420f : 0x470f, reg, yes);
            return true;
        }
        if (op != '+' && op != '-' && op != '*' && op != '&' && op != '^' && op != '|'
            && op != ShiftLeft && op != ShiftRight) return false;
        const auto& left = w.Tree[node.Left];
        const auto& right = w.Tree[node.Right];
        // Compute the shift and the low-order sum independently for x*(2^k+1)+y.
        if (w.Optimization && id == w.Leaf.Result && op == '+' && left.Op == '*' && MachineType(w, left.TypeId) == ULong
            && ArgumentRegister(w, left.Left) && ArgumentRegister(w, node.Right)
            && w.Tree[left.Right].Op == ImmediateNode)
        {
            Word power = w.Tree[left.Right].Value - 1;
            if (power >= 16 && power <= 0x40000000 && !(power & (power - 1)))
            {
                Id shift = 0;
                while (power > 1)
                {
                    ++shift;
                    power >>= 1;
                }
                Id x = ArgumentRegister(w, left.Left);
                Id y = ArgumentRegister(w, node.Right);
                Emit(w, 0x148d48, 3);
                One(w, static_cast<Byte>(8 * x + y));
                RegisterOp(w, 0xc1, 4, x);
                One(w, static_cast<Byte>(shift));
                Emit(w, 0x048d48, 3);
                One(w, static_cast<Byte>(8 * x + 2));
                return true;
            }
        }
        // Factor a common unsigned argument and fold the bias into LEA.
        if (w.Optimization && op == '+' && reg < 8 && left.Op == '*' && right.Op == '*' &&
            MachineType(w, left.TypeId) == ULong && MachineType(w, right.TypeId) == ULong && w.Tree[left.Left].Op == '*' &&
            w.Tree[left.Right].Op == ImmediateNode && w.Tree[right.Right].Op == ImmediateNode)
        {
            const auto& square = w.Tree[left.Left];
            Id arg = ArgumentRegister(w, right.Left);
            Word scale = w.Tree[left.Right].Value;
            Word bias = w.Tree[right.Right].Value;
            if (arg && ArgumentRegister(w, square.Left) == arg && ArgumentRegister(w, square.Right) == arg
                && (scale == 3 || scale == 5 || scale == 9) && bias < 128)
            {
                Emit(w, 0x8d48, 2);
                One(w, static_cast<Byte>(0x44 + 8 * reg));
                One(w, static_cast<Byte>((scale == 3 ? 64 : scale == 5 ? 128 : 192) + 9 * arg));
                One(w, static_cast<Byte>(bias));
                RegisterOp(w, 0xaf0f, reg, arg);
                return true;
            }
        }
        if (op == '+' && reg < 8 && ArgumentRegister(w, node.Left) && ArgumentRegister(w, node.Right))
        {
            Emit(w, 0x8d48, 2);
            One(w, static_cast<Byte>(4 + 8 * reg));
            One(w, static_cast<Byte>(8 * ArgumentRegister(w, node.Left) + ArgumentRegister(w, node.Right)));
            return true;
        }
        if (op == '&' && ArgumentRegister(w, node.Left) && right.Op == ImmediateNode &&
            (right.Value == 255 || right.Value == 65535))
        {
            RegisterOp(w, right.Value == 255 ? 0xb60f : 0xb70f, reg, ArgumentRegister(w, node.Left));
            return true;
        }
        if (w.Optimization && op == '|' && left.Op == ShiftLeft && right.Op == ShiftRight &&
            MachineType(w, left.TypeId) == ULong && MachineType(w, right.TypeId) == ULong && ArgumentRegister(w, left.Left) &&
            ArgumentRegister(w, left.Left) == ArgumentRegister(w, right.Left) &&
            w.Tree[left.Right].Op == ImmediateNode && w.Tree[right.Right].Op == ImmediateNode &&
            w.Tree[left.Right].Value < 64 && w.Tree[right.Right].Value < 64 &&
            w.Tree[left.Right].Value + w.Tree[right.Right].Value == 64)
        {
            RegisterOp(w, 0x8b, reg, ArgumentRegister(w, left.Left));
            RegisterOp(w, 0xc1, 0, reg);
            One(w, static_cast<Byte>(w.Tree[left.Right].Value));
            return true;
        }
        if (w.Optimization && op == '*' && left.Op == '+' && MachineType(w, left.TypeId) == ULong &&
            w.Tree[left.Right].Op == ImmediateNode && w.Tree[left.Left].Op == '*' &&
            MachineType(w, w.Tree[left.Left].TypeId) == ULong && right.Op == ImmediateNode && depth < 5)
        {
            const auto& product = w.Tree[left.Left];
            const auto& factor = w.Tree[product.Right];
            if (factor.Op == ImmediateNode && factor.Value <= 65535 && right.Value <= 32767
                && w.Tree[left.Right].Value <= 65535)
            {
                Word scale = factor.Value * right.Value;
                Word bias = w.Tree[left.Right].Value * right.Value;
                if (!Scalar(w, product.Left, depth, budget - 1)) return false;
                if (!ShiftProduct(w, reg, Scratch(depth + 1), scale))
                {
                    RegisterOp(w, 0x69, reg, reg);
                    Emit(w, scale, 4);
                }
                RegisterOp(w, bias < 128 ? 0x83 : 0x81, 0, reg);
                Emit(w, bias, bias < 128 ? 1 : 4);
                return true;
            }
        }
        if (op == '*' && right.Op == ImmediateNode && right.TypeId >= Char && right.TypeId <= ULong
            && (right.Value == 3 || right.Value == 5 || right.Value == 9) && reg < 8)
        {
            Id base = ArgumentRegister(w, node.Left);
            if (!base)
            {
                if (!Scalar(w, node.Left, depth, budget - 1)) return false;
                base = reg;
            }
            Id scale = right.Value == 3 ? 1 : right.Value == 5 ? 2 : 3;
            Emit(w, 0x8d48, 2);
            One(w, static_cast<Byte>(4 + 8 * reg));
            One(w, static_cast<Byte>((scale << 6) + 9 * base));
            return true;
        }
        if (op == '*' && ArgumentRegister(w, node.Left) && right.Op == ImmediateNode &&
            right.Value <= 0x7fffffff && right.TypeId >= Char && right.TypeId <= ULong)
        {
            Word value = right.Value;
            if (!w.Optimization || value < 15 || ((value - 1) & (value - 2) && (value + 1) & value))
            {
                RegisterOp(w, value < 128 ? 0x6b : 0x69, reg, ArgumentRegister(w, node.Left));
                Emit(w, value, value < 128 ? 1 : 4);
                return true;
            }
        }
        if (!Scalar(w, node.Left, depth, budget - 1)) return false;
        if (op == ShiftLeft || op == ShiftRight)
        {
            if (right.Op != ImmediateNode || right.Value >= 64) return false;
            RegisterOp(w, 0xc1, op == ShiftLeft ? 4 : 5, reg);
            One(w, static_cast<Byte>(right.Value));
            return true;
        }
        if (right.Op == ImmediateNode && right.Value <= 0x7fffffff &&
            right.TypeId >= Char && right.TypeId <= ULong)
        {
            if (op == '*' && depth < 5 && ShiftProduct(w, reg, Scratch(depth + 1), right.Value)) return true;
            bool small = right.Value < 128;
            if (op == '*') RegisterOp(w, small ? 0x6b : 0x69, reg, reg);
            else
            {
                Id ext = op == '+' ? 0 : op == '|' ? 1 : op == '&' ? 4 : op == '-' ? 5 : 6;
                RegisterOp(w, small ? 0x83 : 0x81, ext, reg);
            }
            Emit(w, right.Value, small ? 1 : 4);
            return true;
        }
        Id instruction = op == '+' ? 3 : op == '-' ? 0x2b : op == '*' ? 0xaf0f :
            op == '&' ? 0x23 : op == '|' ? 0x0b : 0x33;
        // A repeated pure binary expression can use its first result twice.
        if (w.Optimization && MachineType(w, left.TypeId) == ULong && MachineType(w, right.TypeId) == ULong && left.Op == right.Op &&
            (left.Op == '+' || left.Op == '-' || left.Op == '*' || left.Op == '^') &&
            ArgumentRegister(w, left.Left) && ArgumentRegister(w, left.Right) &&
            ArgumentRegister(w, left.Left) == ArgumentRegister(w, right.Left) &&
            ArgumentRegister(w, left.Right) == ArgumentRegister(w, right.Right))
        {
            RegisterOp(w, instruction, reg, reg);
            return true;
        }
        Id source = ArgumentRegister(w, node.Right);
        if (!source)
        {
            if (!Scalar(w, node.Right, depth + 1, budget - 1)) return false;
            source = Scratch(depth + 1);
        }
        RegisterOp(w, instruction, reg, source);
        return true;
    }

    auto ArrayRead(Workspace& w, Id id, Id distance) noexcept -> bool
    {
        const auto& load = w.Tree[id];
        if (load.Op != IndirectNode || MachineType(w, load.TypeId) != ULong) return false;
        const auto& address = w.Tree[load.Left];
        if (address.Op != '+' || !LocalUse(w, address.Left, w.Leaf.First)
            || (PointedQualifiers(w, address.Left) & 2)) return false;
        Id index = w.Leaf.Local[1];
        if (!distance) return LocalUse(w, address.Right, index);
        const auto& offset = w.Tree[address.Right];
        return offset.Op == '+' && LocalUse(w, offset.Left, index)
            && w.Tree[offset.Right].Op == ImmediateNode && w.Tree[offset.Right].Value == distance;
    }

    // Four independent sums keep the packed add chains off the critical path.
    // The tail starts at the first unread element, even for unaligned arrays.
    auto PackedSum(Workspace& w, bool odd) noexcept -> void
    {
        Emit(w, 0xf28948, 3); // mov rdx,rsi
        Emit(w, 0xf8e28348, 4); // and rdx,-8
        Emit(w, 0x840f, 2);
        Id skip = w.CodeSize;
        Emit(w, 0, 4);
        for (Id i = 0; i < 4; ++i) Emit(w, 0xc0ef0f66 + (i * 9 << 24), 4);
        if (odd)
        {
            Emit(w, 0xff760f66, 4); // pcmpeqd xmm7,xmm7
            Emit(w, 0xf76f0f66, 4);
            Emit(w, 0x3fd6730f66ull, 5); // psrlq xmm6,63
        }
        Id loop = w.CodeSize;
        for (Id i = 0; i < 4; ++i)
        {
            Emit(w, (w.Features & CpuSse3) ? 0x64f00ff2 : 0x646f0ff3, 4); // lddqu or movdqu
            One(w, 0xcf);
            One(w, static_cast<Byte>(16 * i));
            if (odd)
            {
                // ~((x & 1) - 1) & x keeps just the odd lanes.
                Emit(w, 0xee6f0f66, 4);
                Emit(w, 0xecdb0f66, 4);
                Emit(w, 0xefd40f66, 4);
                Emit(w, 0xecdf0f66, 4);
            }
            Emit(w, (odd ? 0xc5d40f66 : 0xc4d40f66) + (i * 8 << 24), 4);
        }
        Emit(w, 0x08c18348, 4);
        Emit(w, 0xd13948, 3);
        Emit(w, 0x850f, 2);
        Emit(w, loop - w.CodeSize - 4, 4);
        Emit(w, 0xc2d40f66, 4);
        Emit(w, 0xcbd40f66, 4);
        Emit(w, 0xc1d40f66, 4);
        Emit(w, 0x4ec8700f66ull, 5);
        Emit(w, 0xc1d40f66, 4);
        Emit(w, 0xc07e0f4866ull, 5);
        Little(w.Image + skip, w.CodeSize - skip - 4, 4);
    }

    // Use independent integer accumulators on targets without vector code.
    auto IntegerSum(Workspace& w) noexcept -> void
    {
        Emit(w, 0xf28948, 3);
        Emit(w, 0xfce28348, 4);
        Emit(w, 0x840f, 2);
        Id skip = w.CodeSize;
        Emit(w, 0, 4);
        Emit(w, 0xc03145, 3); // xor r8d,r8d
        Id loop = w.CodeSize;
        Emit(w, 0xcf040348, 4);
        Emit(w, 0x08cf44034cull, 5);
        Emit(w, 0x10cf440348ull, 5);
        Emit(w, 0x18cf44034cull, 5);
        Emit(w, 0x04c18348, 4);
        Emit(w, 0xd13948, 3);
        One(w, 0x75);
        One(w, static_cast<Byte>(loop - w.CodeSize - 1));
        RegisterOp(w, 3, 0, 8);
        Little(w.Image + skip, w.CodeSize - skip - 4, 4);
    }

    // The scalar tail is shared with O1. R8 marks the last complete group.
    auto UnrollProducts(Workspace& w) noexcept -> void
    {
        Id width = w.Optimization >= 3 ? 8 : 4;
        Emit(w, 0xf08949, 3); // mov r8,rsi
        Emit(w, width == 8 ? 0xf8e08349 : 0xfce08349, 4);
        Emit(w, 0x840f, 2);
        Id skip = w.CodeSize;
        Emit(w, 0, 4);
        // In unsigned arithmetic, a*b + b*c = (a+c)*b modulo 2^64.
        // Retain c for the next pair. Never read beyond the original last product.
        Emit(w, 0x178b48, 3);
        Id loop = w.CodeSize;
        for (Id i = 0; i < width; i += 2)
        {
            Emit(w, 0xcf4c8b4c, 4); // mov r9,[rdi+rcx*8+disp]
            One(w, static_cast<Byte>(8 * (i + 2)));
            RegisterOp(w, 3, 2, 9);
            Emit(w, 0xcf54af0f48ull, 5);
            One(w, static_cast<Byte>(8 * (i + 1)));
            RegisterOp(w, 3, 0, 2);
            RegisterOp(w, 0x8b, 2, 9);
        }
        Emit(w, width == 8 ? 0x08c18348 : 0x04c18348, 4);
        Emit(w, 0xc1394c, 3);
        Emit(w, 0x850f, 2);
        Emit(w, loop - w.CodeSize - 4, 4);
        Little(w.Image + skip, w.CodeSize - skip - 4, 4);
    }

    auto Reduction(Workspace& w) noexcept -> bool
    {
        auto& p = w.Leaf;
        Id sum = p.Local[0];
        Id index = p.Local[1];
        const auto& test = w.Tree[p.Test];
        const auto& step = w.Tree[p.Step];
        const auto& update = w.Tree[p.Update];
        if (update.Op != '=' && update.Op != Compound + '+') return false;
        const auto& rhs = w.Tree[update.Right];
        const auto& guard = w.Tree[p.Guard];
        if (p.Phase != LeafExit || !LocalUse(w, p.Result, sum) || MachineType(w, w.Names[sum].TypeId) != ULong
            || MachineType(w, w.Names[index].TypeId) != Long || test.Op != '<' || !LocalUse(w, test.Left, index)
            || !LocalUse(w, test.Right, p.Second) || !LocalUse(w, update.Left, sum)
            || (step.Op != PrefixNode && step.Op != PostfixNode) || step.Right != PlusPlus
            || !LocalUse(w, step.Left, index)) return false;
        for (Id i = 0; i < 2; ++i)
        {
            const auto& init = w.Tree[p.Initial[i]];
            if (init.Op != ImmediateNode || init.Value || init.TypeId < Char || init.TypeId > ULong) return false;
        }
        bool add = update.Op == Compound + '+';
        bool load = ArrayRead(w, update.Right, 0);
        Emit(w, 0xc031, 2); // accumulator
        Emit(w, 0xc931, 2); // index
        Emit(w, 0xf68548, 3);
        Emit(w, 0x8e0f, 2);
        Id exit = w.CodeSize;
        Emit(w, 0, 4);
        bool odd = add && load && guard.Op == '&' && ArrayRead(w, guard.Left, 0)
            && w.Tree[guard.Right].Op == ImmediateNode && w.Tree[guard.Right].Value == 1;
        bool canPack = w.Optimization >= 2 && !w.NoVectorize;
        bool maximum = update.Op == '=' && load && guard.Op == '>' && ArrayRead(w, guard.Left, 0)
            && LocalUse(w, guard.Right, sum);
        bool packed = add && load && (!p.Guard || odd) && canPack;
        bool packedMax = maximum && canPack && (w.Features & CpuSse42) && (w.Features & CpuSse41);
        bool products = add && !p.Guard && rhs.Op == '*' && ArrayRead(w, rhs.Left, 0)
            && ArrayRead(w, rhs.Right, 1);
        bool integer = add && load && !p.Guard && (w.Optimization == 1 || (w.Optimization && w.NoVectorize));
        if (packed || packedMax || integer || (products && w.Optimization >= 1))
        {
            if (packedMax) PackedMaximum(w);
            else if (packed && w.VectorBits) WideSum(w, odd);
            else if (packed) PackedSum(w, odd);
            else if (integer) IntegerSum(w);
            else UnrollProducts(w);
            Emit(w, 0xf13948, 3);
            Emit(w, 0x0175, 2);
            One(w, 0xc3);
        }
        Id loop = w.CodeSize;
        if (add && load && !p.Guard) Emit(w, 0xcf040348, 4);
        else if (products)
        {
            Emit(w, 0xcf148b48, 4);
            Emit(w, 0x08cf54af0f48ull, 6);
            Emit(w, 0xd00148, 3);
        }
        else if (odd)
        {
            Emit(w, 0xcf148b48, 4);
            Emit(w, 0xc03145, 3); // xor r8d,r8d
            Emit(w, 0x01c2f6, 3); // test dl,1
            Emit(w, 0xc2450f4c, 4); // cmovne r8,rdx
            Emit(w, 0xc0014c, 3);
        }
        else if (maximum)
        {
            Emit(w, 0xcf148b48, 4);
            Emit(w, 0xd03948, 3);
            Emit(w, 0xc2420f48, 4);
        }
        else if (!p.Guard && update.Op == '=' && rhs.Op == '*' && w.Tree[rhs.Left].Op == '^'
            && LocalUse(w, w.Tree[rhs.Left].Left, sum) && ArrayRead(w, w.Tree[rhs.Left].Right, 0)
            && w.Tree[rhs.Right].Op == ImmediateNode && w.Tree[rhs.Right].Value <= 0x7fffffff)
        {
            Emit(w, 0xcf043348, 4);
            if (!ShiftProduct(w, 0, 2, w.Tree[rhs.Right].Value))
            {
                Emit(w, 0xc06948, 3);
                Emit(w, w.Tree[rhs.Right].Value, 4);
            }
        }
        else return false;
        Emit(w, 0xc1ff48, 3);
        Emit(w, 0xf13948, 3);
        One(w, 0x75);
        One(w, static_cast<Byte>(loop - w.CodeSize - 1));
        Little(w.Image + exit, w.CodeSize - exit - 4, 4);
        return true;
    }

    auto OptimizeLeaf(Workspace& w, Function& fn, Id labels, Id fixups) noexcept -> void
    {
        const auto& p = w.Leaf;
        if (!w.DirectLeaves || w.Status || !p.Result || p.Phase == LeafRejected || !fn.Body
            || fn.Owner || fn.PackName || fn.ObjectName || fn.Contracts || (fn.Flags & MsAbi)
            || w.SiteCount || w.Active.Handle || w.CodeSize > ImageLimit - 4096 || w.Nodes > 128
            || w.LabelCount < labels || p.Count > 2) return;
        Id result = w.Names[fn.SymbolId].TypeId;
        bool real = result == Float || result == Double;
        if (real)
        {
            if (!w.Optimization || p.Count || p.Phase || fn.Count < 2 || fn.Count > 3) return;
        }
        else if (fn.Count != 2 || MachineType(w, result) != ULong) return;
        // A volatile local or argument must retain every observable access.
        for (Id i = 0; i < p.Count + fn.Count; ++i)
        {
            Id symbol = i >= fn.Count ? p.Local[i - fn.Count] : i == 0 ? p.First : i == 1 ? p.Second : p.Third;
            const auto& item = w.Names[symbol];
            if (real && item.TypeId != result) return;
            if ((item.ObjectCv | w.Shapes[item.TypeId].Cv) & 2) return;
        }
        // Restrict the control flow to constructs recorded by the statement parser.
        Id guards = 0;
        Id loops = 0;
        for (Id i = fn.Body; i < fn.End; ++i)
        {
            const auto& token = w.Stream[i];
            if (token.Kind == ',') return;
            if (token.Kind != Identifier) continue;
            if (Is(w, i, "if")) ++guards;
            else if (Is(w, i, "for")) ++loops;
            else if (!Is(w, i, "return") && !Is(w, i, "long") && !Is(w, i, "unsigned")
                && token.Link != w.Names[p.First].Name && token.Link != w.Names[p.Second].Name
                && (!p.Third || token.Link != w.Names[p.Third].Name)
                && token.Link != w.Names[p.Local[0]].Name && token.Link != w.Names[p.Local[1]].Name) return;
        }
        if (guards != (p.Guard ? 1u : 0u) || loops != (p.Test ? 1u : 0u)) return;
        for (Id i = fixups; i < w.Fixups; ++i)
            if (w.References[i].Target <= labels) return;
        for (Id i = labels + 1; i <= w.LabelCount; ++i)
            if (w.Labels[i].Name || w.Labels[i].Section != TextSection) return;
        Id a = w.Names[p.First].TypeId;
        Id b = w.Names[p.Second].TypeId;
        Id start = w.CodeSize;
        bool valid = false;
        if (real) valid = RealLeaf(w, result);
        else if (!p.Count && !p.Phase && MachineType(w, a) == ULong && MachineType(w, b) == ULong)
        {
            valid = Scalar(w, p.Result, 0, 32);
            Id end = w.CodeSize;
            bool scheduled = ParallelProducts(w, p.Result) || ScheduleExpression(w, p.Result);
            if (scheduled && (!valid || w.CodeSize - end < end - start))
            {
                Id output = start;
                for (Id i = end; i < w.CodeSize; ++i) w.Image[output++] = w.Image[i];
                end = output;
                valid = true;
            }
            for (Id i = end; i < w.CodeSize; ++i) w.Image[i] = 0;
            w.CodeSize = end;
        }
        else if (p.Count == 2 && w.Shapes[a].Kind == PointerType
            && MachineType(w, w.Shapes[a].Base) == ULong && MachineType(w, b) == Long) valid = Reduction(w);
        if (!valid)
        {
            for (Id i = start; i < w.CodeSize; ++i) w.Image[i] = 0;
            w.CodeSize = start;
            return;
        }
        One(w, 0xc3);
        // The CIE already describes a leaf without a frame.
        Id destination = w.Labels[fn.Label].Offset;
        fn.Frameless = true;
        for (Id i = start; i < w.CodeSize; ++i) w.Image[destination++] = w.Image[i];
        for (Id i = labels + 1; i <= w.LabelCount; ++i) w.Labels[i] = Label{};
        // The object writer expects untouched bytes after .text to be zero.
        for (Id i = destination; i < w.CodeSize; ++i) w.Image[i] = 0;
        for (Id i = fixups; i < w.Fixups; ++i) w.References[i] = Fixup{};
        w.LabelCount = labels;
        w.Fixups = fixups;
        w.CodeSize = destination;
        fn.CodeEnd = destination;
        fn.LocalBytes = 0;
    }
}
