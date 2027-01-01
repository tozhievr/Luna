/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.BitcodeCalls;

export namespace luna::native
{
    auto MicroInstruction(Workspace& w, const MicroFunction& fn, Id block, Id index) noexcept -> Id
    {
        return fn.Body + 28 * Read32(w, micro.Blocks[block] + 4 + index * 4);
    }

    // A phi group is a parallel copy on the incoming edge. Read all the
    // old values before updating any of the destinations, even on a loop.
    auto MicroEdge(Workspace& w, const MicroFunction& fn, Id from, Id to) noexcept -> void
    {
        if (to >= fn.Blocks)
        {
            Fail(w, "invalid LMIR branch target");
            return;
        }
        Id count = Read32(w, micro.Blocks[to]);
        Id copies = 0;
        while (copies < count && !w.Status)
        {
            Id ins = MicroInstruction(w, fn, to, copies);
            if (w.Source[ins] != IrPhi) break;
            Id start = Read32(w, ins + 12);
            Id pairs = Read32(w, ins + 16);
            if (start > fn.Operands || pairs > (fn.Operands - start) / 2)
            {
                Fail(w, "invalid LMIR phi range");
                return;
            }
            Id value = 0xffffffffu;
            for (Id i = 0; i < pairs; ++i)
            {
                Id pos = fn.Arguments + start * 4 + i * 8;
                if (Read32(w, pos + 4) != from) continue;
                value = Read32(w, pos);
                break;
            }
            if (value >= fn.Values || ValueTag(w, fn, value) != static_cast<Byte>(w.Source[ins + 1]))
            {
                Fail(w, "invalid LMIR phi input");
                return;
            }
            MicroLoad(w, fn, value);
            Push(w);
            ++copies;
        }
        while (copies && !w.Status)
        {
            Id ins = MicroInstruction(w, fn, to, --copies);
            Pop(w, 0);
            MicroSave(w, fn, Read32(w, ins + 4));
        }
        Jump(w, micro.Targets[to]);
    }

    auto MicroReturn(Workspace& w, const MicroFunction& fn, Id value) noexcept -> void
    {
        if (fn.Result)
        {
            if (ValueTag(w, fn, value) != fn.Result)
            {
                Fail(w, "invalid LMIR return type");
                return;
            }
            Id type = w.Names[w.Routines[w.Current].SymbolId].TypeId;
            MicroLoad(w, fn, value, IsSigned(w, type));
            if (Floating(type)) Emit(w, 0xc06e0f4866ull, 5);
            else Normalize(w, type);
        }
        else if (value != 0xffffffffu) Fail(w, "unexpected LMIR return value");
        Epilogue(w);
    }

    auto MicroAllocate(Workspace& w, Id bits, Word size) noexcept -> void
    {
        if (bits > 16 || size > 4 * 1024 * 1024 || size + (1u << bits) > 4 * 1024 * 1024 - w.Frame)
        {
            Limit(w, "LMIR automatic storage exhausted");
            return;
        }
        w.Frame += static_cast<Id>(size);
        if (bits <= 4)
        {
            w.Frame = Align(w.Frame, 1u << bits);
            FrameAddress(w, w.Frame);
        }
        else
        {
            FrameAddress(w, w.Frame | (bits << 24));
            w.Frame += (1u << bits) - 1;
        }
    }

    auto MicroEmit(Workspace& w, const MicroFunction& fn, Id block, Id ins) noexcept -> void
    {
        Id op = static_cast<Byte>(w.Source[ins]);
        Id tag = static_cast<Byte>(w.Source[ins + 1]);
        Id condition = static_cast<Byte>(w.Source[ins + 2]);
        Id dst = Read32(w, ins + 4);
        Id a = Read32(w, ins + 8);
        Id b = Read32(w, ins + 12);
        Id c = Read32(w, ins + 16);
        Word imm = Read64(w, ins + 20);
        if (op == IrPhi) return;
        if (op == IrBr) MicroEdge(w, fn, block, a);
        else if (op == IrCondBr)
        {
            Id other = LabelId(w);
            MicroLoad(w, fn, a);
            Branch(w, other, false);
            MicroEdge(w, fn, block, b);
            Here(w, other);
            MicroEdge(w, fn, block, c);
        }
        else if (op == IrRet) MicroReturn(w, fn, a);
        else if (op == IrUnreachable) Emit(w, 0x0b0f, 2);
        else if (op == IrFence)
        {
            // LMIR v1 assigned this opcode to several unrelated operations.
            // There is no order or scope, and an older producer also used it
            // for unlowered expressions. Never invent executable semantics.
            Fail(w, "ambiguous LMIR v1 fence, rebuild the module from source with Luna Native");
        }
        else
        {
            Id type = MicroType(w, tag, op == IrFPToSI);
            if (op == IrParam)
            {
                if (imm >= fn.Parameters || ValueTag(w, fn, static_cast<Id>(imm)) != tag)
                {
                    Fail(w, "invalid LMIR parameter");
                    return;
                }
                FrameAddress(w, micro.Parameters[static_cast<Id>(imm)]);
                Fetch(w, type);
            }
            else if (op == IrIConst || op == IrFConst) LoadValue(w, imm);
            else if (op == IrAlloca) MicroAllocate(w, a, imm);
            else if (op == IrSymAddr) StaticAddress(w, MicroSymbolLabel(w, bitcode.Units[fn.Unit], imm));
            else if ((op >= IrAdd && op <= IrFDiv) || op == IrICmp || op == IrFCmp)
                MicroBinary(w, fn, op, condition, a, b);
            else if (op == IrFNeg)
            {
                MicroLoad(w, fn, a);
                Emit(w, 0xb948, 2);
                Emit(w, type == Float ? 0x80000000u : 0x8000000000000000ull, 8);
                Calculate(w, '^', false);
            }
            else if (op == IrSelect) MicroSelect(w, fn, a, b, c);
            else if (op >= IrZExt && op <= IrBitcast)
            {
                Id from = MicroLoad(w, fn, a, op == IrSExt || op == IrSIToFP);
                if (op == IrSExt && from == Boolean) Emit(w, 0xd8f748, 3);
                if (op != IrBitcast && tag != 1) Cast(w, from, type);
            }
            else if (op >= IrLoad && op <= IrMemSet)
                MicroMemory(w, fn, op, type, a, b, imm);
            else if (op == IrCall) MicroCall(w, fn, ins);
            else Fail(w, "unsupported LMIR instruction");
            if (op == IrStore || op == IrMemCpy || op == IrMemSet || (op == IrCall && !tag)) return;
            if (!tag || ValueTag(w, fn, dst) != tag) Fail(w, "invalid LMIR result type");
            if (tag == 1) Emit(w, 0x01e083, 3);
            MicroSave(w, fn, dst);
        }
    }

    auto CompileBitcode(Workspace& w, const MicroFunction& fn) noexcept -> void
    {
        if (!fn.Blocks || fn.Blocks > TypeLimit || fn.Values > NodeLimit ||
            fn.Parameters > ArgumentLimit || (fn.Flags & 1))
        {
            Fail(w, "unsupported LMIR function layout");
            return;
        }
        micro.Base = Align(w.Frame, 8) + 8;
        w.Frame = micro.Base - 8 + fn.Values * 8;
        Id pos = fn.Graph;
        for (Id i = 0; i < fn.Blocks && !w.Status; ++i)
        {
            micro.Blocks[i] = pos;
            micro.Targets[i] = LabelId(w);
            pos += 4 + 4 * Read32(w, pos);
        }
        for (Id i = 0; i < fn.Blocks && !w.Status; ++i)
        {
            Here(w, micro.Targets[i]);
            Id count = Read32(w, micro.Blocks[i]);
            bool first = true;
            if (!count) Fail(w, "empty LMIR block");
            for (Id j = 0; j < count && !w.Status; ++j)
            {
                Id ins = MicroInstruction(w, fn, i, j);
                Id op = static_cast<Byte>(w.Source[ins]);
                bool terminal = op >= IrBr && op <= IrUnreachable;
                if (terminal != (j + 1 == count) || (op == IrPhi && (!i || !first)))
                {
                    Fail(w, "invalid LMIR block structure");
                    return;
                }
                if (op != IrPhi) first = false;
                MicroEmit(w, fn, i, ins);
            }
        }
    }
}
