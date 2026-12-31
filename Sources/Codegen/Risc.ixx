/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Mir;
export import Skarn.Printer;

export namespace luna::skarn
{

    // Leaf integer functions. Virtual registers 0..5 use the first six
    // argument registers after saving the incoming parameters to their homes.
    struct Risc
    {
        Writer out;
        bool arm = false;
        slice<const Instruction> ops;
        slice<const Index> loc;
        unsigned frame;
        unsigned scratch;

        auto Reg(unsigned index) const noexcept -> Text
        {
            if (arm)
            {
                if (index == 0) return text("x9");
                if (index == 1) return text("x10");
                if (index == 2) return text("x11");
                return text("x12");
            }
            if (index == 0) return text("t0");
            if (index == 1) return text("t1");
            if (index == 2) return text("t2");
            return text("t3");
        }

        auto Arg(unsigned index) noexcept -> void
        {
            out.Put(arm ? 'x' : 'a');
            out.Number(index);
        }

        auto Move() noexcept -> void { out.Emit(arm ? text("  mov ") : text("  mv ")); }

        auto Constant(unsigned dest, Word value) noexcept -> void
        {
            if (!arm)
            {
                out.Emit(text("  li "));
                out.Emit(Reg(dest));
                out.Emit(text(", 0x"));
                for (unsigned i = 16; i; --i)
                {
                    unsigned n = static_cast<unsigned>((value >> (4 * (i - 1))) & 15ull);
                    out.Put(static_cast<char>(n < 10 ? n + 48 : n + 87));
                }
                out.Put(10);
                return;
            }
            for (unsigned shift = 0; shift < 64; shift += 16)
            {
                auto part = (value >> shift) & 65535ull;
                if (!part && shift) continue;
                out.Emit(shift ? text("  movk ") : text("  movz "));
                out.Emit(Reg(dest));
                out.Emit(text(", #"));
                out.Number(part);
                out.Emit(text(", lsl #"));
                out.Number(shift);
                out.Put(10);
            }
        }

        auto Adjust(bool down) noexcept -> void
        {
            if (!frame) return;
            Constant(3, frame);
            out.Emit(down ? text("  sub sp, sp, ") : text("  add sp, sp, "));
            out.Emit(Reg(3));
            out.Put(10);
        }

        auto Access(bool write, unsigned r, Index location) noexcept -> void
        {
            if (!write && Rematerialized(location))
            {
                Constant(r, ops[location - remat_base].immediate);
                return;
            }
            if (location < registers)
            {
                Move();
                if (write) Arg(registers - 1 - location);
                else out.Emit(Reg(r));
                out.Emit(text(", "));
                if (write) out.Emit(Reg(r));
                else Arg(registers - 1 - location);
                out.Put(10);
                return;
            }
            Stack(write, r, scratch + (location - registers) * 8);
        }

        auto Stack(bool write, Index r, Index offset) noexcept -> void
        {
            if (arm)
            {
                out.Emit(write ? text("  str ") : text("  ldr "));
                out.Emit(Reg(r));
                out.Emit(text(", [sp, #"));
                out.Number(offset);
                out.Emit(text("]\n"));
            }
            else
            {
                if (offset > 2047)
                {
                    Constant(3, offset);
                    out.Emit(text("  add t3, sp, t3\n"));
                }
                out.Emit(write ? text("  sd ") : text("  ld "));
                out.Emit(Reg(r));
                out.Emit(text(", "));
                if (offset > 2047) out.Emit(text("0(t3)\n"));
                else
                {
                    out.Number(offset);
                    out.Emit(text("(sp)\n"));
                }
            }
        }

        auto Binary(Text op) noexcept -> void
        {
            out.Emit(text("  "));
            out.Emit(op);
            out.Emit(arm ? text(" x9, x9, x10\n") : text(" t0, t0, t1\n"));
        }

        auto Compare(Code c) noexcept -> void
        {
            if (arm)
            {
                out.Emit(text("  cmp x9, x10\n  cset x9, "));
                if (c == Code::SetE) out.Emit(text("eq"));
                if (c == Code::SetNE) out.Emit(text("ne"));
                if (c == Code::SetL) out.Emit(text("lt"));
                if (c == Code::SetG) out.Emit(text("gt"));
                if (c == Code::SetB) out.Emit(text("lo"));
                if (c == Code::SetA) out.Emit(text("hi"));
                out.Put(10);
            }
            else if (c == Code::SetE || c == Code::SetNE)
            {
                Binary(text("xor"));
                out.Emit(c == Code::SetE ? text("  seqz t0, t0\n") : text("  snez t0, t0\n"));
            }
            else if (c == Code::SetG) out.Emit(text("  slt t0, t1, t0\n"));
            else if (c == Code::SetA) out.Emit(text("  sltu t0, t1, t0\n"));
            else Binary(c == Code::SetL ? text("slt") : text("sltu"));
        }

        auto Branch(const Instruction& op, bool invert) noexcept -> void
        {
            Access(false, 0, loc[op.a]);
            Access(false, 1, loc[op.b]);
            Code c = op.code;
            if (arm)
            {
                out.Emit(text("  cmp x9, x10\n  b."));
                if (c == Code::SetE) out.Emit(invert ? text("eq") : text("ne"));
                if (c == Code::SetNE) out.Emit(invert ? text("ne") : text("eq"));
                if (c == Code::SetL) out.Emit(invert ? text("lt") : text("ge"));
                if (c == Code::SetG) out.Emit(invert ? text("gt") : text("le"));
                if (c == Code::SetB) out.Emit(invert ? text("lo") : text("hs"));
                if (c == Code::SetA) out.Emit(invert ? text("hi") : text("ls"));
                out.Emit(text(" .Lfalse"));
            }
            else
            {
                if (c == Code::SetE) out.Emit(invert ? text("  beq") : text("  bne"));
                if (c == Code::SetNE) out.Emit(invert ? text("  bne") : text("  beq"));
                if (c == Code::SetL || c == Code::SetG) out.Emit(invert ? text("  blt") : text("  bge"));
                if (c == Code::SetB || c == Code::SetA) out.Emit(invert ? text("  bltu") : text("  bgeu"));
                if (c == Code::SetG || c == Code::SetA) out.Emit(text(" t1, t0, .Lfalse"));
                else out.Emit(text(" t0, t1, .Lfalse"));
            }
        }

        auto GetInstruction(Index i, const Instruction& op) noexcept -> void
        {
            auto c = op.code;
            if (c == Code::Skip || Rematerialized(loc[i])) return;
            if (c == Code::Mov) Constant(0, op.immediate);
            else
            {
                Access(false, 0, loc[op.a]);
                if (op.b != none) Access(false, 1, loc[op.b]);
                switch (c)
                {
                    case Code::Read:
                        if (op.b != none)
                        {
                            if (op.immediate == 8) out.Emit(text("  ldr x9, [x9, x10, lsl #3]\n"));
                            else out.Emit(text("  ldr x9, [x9, x10]\n"));
                        }
                        else out.Emit(arm ? text("  ldr x9, [x9]\n") : text("  ld t0, 0(t0)\n"));
                        break;
                    case Code::Write:
                        out.Emit(arm ? text("  str x10, [x9]\n") : text("  sd t1, 0(t0)\n"));
                        return;
                    case Code::Address:
                        Constant(2, op.immediate);
                        out.Emit(arm ? text("  madd x9, x10, x11, x9\n") : text("  mul t1, t1, t2\n  add t0, t0, t1\n"));
                        break;
                    case Code::Add:
                    case Code::Sub:
                        if (op.b != none) Binary(c == Code::Add ? text("add") : text("sub"));
                        else
                        {
                            if (arm) out.Emit(c == Code::Add ? text("  add x9, x9, #") : text("  sub x9, x9, #"));
                            else out.Emit(c == Code::Add ? text("  addi t0, t0, ") : text("  addi t0, t0, -"));
                            out.Number(op.immediate);
                            out.Put(10);
                        }
                        break;
                    case Code::UAddSat:
                        if (arm) out.Emit(text("  adds x9, x9, x10\n  csinv x9, x9, xzr, cc\n"));
                        else out.Emit(text("  add t0, t0, t1\n  sltu t2, t0, t1\n  neg t2, t2\n  or t0, t0, t2\n"));
                        break;
                    case Code::USubSat:
                        if (arm) out.Emit(text("  subs x9, x9, x10\n  csel x9, x9, xzr, cs\n"));
                        else out.Emit(text("  sltu t2, t0, t1\n  sub t0, t0, t1\n  addi t2, t2, -1\n  and t0, t0, t2\n"));
                        break;
                    case Code::SAddSat:
                    case Code::SSubSat:
                        if (arm)
                        {
                            out.Emit(text("  asr x11, x9, #63\n  eor x11, x11, #0x7fffffffffffffff\n"));
                            out.Emit(c == Code::SAddSat ? text("  adds x9, x9, x10\n") : text("  subs x9, x9, x10\n"));
                            out.Emit(text("  csel x9, x9, x11, vc\n"));
                        }
                        else
                        {
                            // Detect overflow from operand and result signs.
                            out.Emit(c == Code::SAddSat ? text("  add t2, t0, t1\n") : text("  sub t2, t0, t1\n"));
                            out.Emit(text("  xor t3, t0, t1\n  xor t1, t0, t2\n"));
                            if (c == Code::SAddSat) out.Emit(text("  not t3, t3\n"));
                            out.Emit(text("  and t3, t3, t1\n  srai t3, t3, 63\n  srai t0, t0, 63\n"));
                            out.Emit(text("  li t1, 0x7fffffffffffffff\n  xor t0, t0, t1\n  xor t0, t0, t2\n"));
                            out.Emit(text("  and t0, t0, t3\n  xor t0, t0, t2\n"));
                        }
                        break;
                    case Code::IMul: Binary(text("mul")); break;
                    case Code::Div:
                        out.Emit(arm ? text("  cbnz x10, 1f\n  brk #0\n1:\n") : text("  bnez t1, 1f\n  ebreak\n1:\n"));
                        Binary(arm ? text("udiv") : text("divu"));
                        break;
                    case Code::Shl: Binary(arm ? text("lsl") : text("sll")); break;
                    case Code::Shr: Binary(arm ? text("lsr") : text("srl")); break;
                    case Code::Sar: Binary(arm ? text("asr") : text("sra")); break;
                    case Code::And: Binary(text("and")); break;
                    case Code::Or: Binary(arm ? text("orr") : text("or")); break;
                    case Code::Xor: Binary(arm ? text("eor") : text("xor")); break;
                    default: Compare(c); break;
                }
            }
            Access(true, 0, loc[i]);
        }

        auto Preserve(Index mask, Index slot, bool restore) noexcept -> void
        {
            for (Index r = 0; r < registers; ++r)
            {
                if (!(mask & (1u << r))) continue;
                Index frame = registers + slot++;
                Access(false, 0, restore ? frame : r);
                Access(true, 0, restore ? r : frame);
            }
        }

        auto Call(const CallSite& site, const Version& v, const AbiPlan& abi, Index id, Type result, Index mask, Index slot) noexcept -> void
        {
            Preserve(mask, slot, false);
            for (Index i = 0; i < site.count; ++i)
            {
                Access(false, 0, loc[v.rep[site.args[i]]]);
                const auto& place = abi.arguments[i];
                if (place.reg == Register::Stack)
                {
                    Stack(true, 0, place.offset);
                    continue;
                }
                Move();
                Arg(place.index);
                out.Emit(text(", "));
                out.Emit(Reg(0));
                out.Put(10);
            }
            out.Emit(arm ? text("  bl ") : text("  call "));
            out.Emit(site.symbol);
            out.Emit(arm ? text("\n  mov x9, x0\n") : text("\n  mv t0, a0\n"));
            if (result == Type::I1) out.Emit(arm ? text("  and x9, x9, #1\n") : text("  andi t0, t0, 1\n"));
            Access(true, 0, loc[id]);
            Preserve(mask, slot, true);
        }

        auto Transfer(const Function& f, const Version& v, const Edge& edge) noexcept -> void
        {
            auto base = f.cfg[edge.target].first;
            if (Direct(v, edge, base, loc))
            {
                for (Index i = 0; i < edge.count; ++i)
                {
                    Index src = loc[v.rep[edge.args[i]]];
                    Index dst = loc[base + i];
                    if (src == dst) continue;
                    if (src < registers && dst < registers)
                    {
                        Move();
                        Arg(registers - 1 - dst);
                        out.Emit(text(", "));
                        Arg(registers - 1 - src);
                        out.Put(10);
                    }
                    else
                    {
                        Access(false, 0, src);
                        Access(true, 0, dst);
                    }
                }
                out.Emit(arm ? text("  b .Lblock") : text("  j .Lblock"));
                out.Number(edge.target);
                out.Put(10);
                return;
            }
            for (unsigned j = 0; j < edge.count; ++j)
            {
                if (loc[base + j] == none) continue;
                Access(false, 0, loc[v.rep[edge.args[j]]]);
                Stack(true, 0, j * 8);
            }
            for (unsigned j = 0; j < edge.count; ++j)
            {
                if (loc[base + j] == none) continue;
                Stack(false, 0, j * 8);
                Access(true, 0, loc[base + j]);
            }
            out.Emit(arm ? text("  b .Lblock") : text("  j .Lblock"));
            out.Number(edge.target);
            out.Put(10);
        }

        auto Encode(const Function& f, const Version& v, const Selected& m, const Allocated& a, const Layout& layout, const AbiPlan& abi) noexcept -> Error
        {
            ops.bind(m.ops);
            loc.bind(a.locations);
            frame = abi.GetFrame(a.slots);
            scratch = frame - a.slots * 8;
            out.Emit(text(".text\n.globl "));
            out.Emit(f.name);
            out.Emit(text("\n.type "));
            out.Emit(f.name);
            out.Emit(text(", %function\n"));
            out.Emit(f.name);
            out.Emit(text(":\n.cfi_startproc\n"));
            if (arm) out.Emit(text("  hint #34\n"));
            if (f.calls)
            {
                if (arm) out.Emit(text("  str x30, [sp, #-16]!\n.cfi_def_cfa_offset 16\n.cfi_offset 30,-16\n"));
                else out.Emit(text("  addi sp, sp, -16\n.cfi_def_cfa_offset 16\n  sd ra, 0(sp)\n.cfi_offset 1,-16\n"));
            }
            Adjust(true);
            out.Emit(text(".cfi_def_cfa_offset "));
            out.Number(frame + abi.saved);
            out.Put(10);
            for (Index i = 0; i < f.inputs; ++i)
            {
                if (loc[i] == none) continue;
                if (loc[i] < registers && f.nodes[i].type != Type::I1)
                {
                    continue;
                }
                const auto& place = abi.inputs[i];
                if (place.reg == Register::Stack) Stack(false, 0, frame + abi.saved + place.offset);
                else
                {
                    Move();
                    out.Emit(Reg(0));
                    out.Emit(text(", "));
                    Arg(place.index);
                    out.Put(10);
                }
                if (f.nodes[i].type == Type::I1)
                    out.Emit(arm ? text("  and x9, x9, #1\n") : text("  andi t0, t0, 1\n"));
                Access(true, 0, loc[i]);
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                const auto& b = f.cfg[i];
                out.Emit(text(".Lblock"));
                out.Number(i);
                out.Emit(text(":\n"));
                for (Index pos = b.first + b.params; pos < b.end; ++pos)
                {
                    Index id = m.order.ids[pos];
                    if (m.ops[id].code == Code::Call) Call(f.sites[f.nodes[id].b], v, abi, id, f.nodes[id].type, a.frames.masks[f.nodes[id].b], a.slots - a.frames.width);
                    else if (id != m.order.test[i]) GetInstruction(id, m.ops[id]);
                }
                if (b.term == Term::Unreachable) out.Emit(arm ? text("  brk #0\n") : text("  ebreak\n"));
                else if (b.term == Term::Return)
                {
                    Access(false, 0, loc[v.rep[b.value]]);
                    out.Emit(arm ? text("  mov x0, x9\n") : text("  mv a0, t0\n"));
                    out.Emit(text(".cfi_remember_state\n"));
                    Adjust(false);
                    if (f.calls)
                    {
                        out.Emit(text(".cfi_def_cfa_offset 16\n"));
                        if (arm) out.Emit(text("  ldr x30, [sp], #16\n.cfi_restore 30\n"));
                        else out.Emit(text("  ld ra, 0(sp)\n.cfi_restore 1\n  addi sp, sp, 16\n"));
                    }
                    out.Emit(text(".cfi_def_cfa_offset 0\n  ret\n.cfi_restore_state\n"));
                }
                else
                {
                    if (b.term == Term::Branch)
                    {
                        if (m.order.test[i] != none) Branch(m.ops[m.order.test[i]], layout.invert[i]);
                        else
                        {
                            Access(false, 0, loc[v.rep[b.value]]);
                            if (layout.invert[i]) out.Emit(arm ? text("  cbnz x9, .Lfalse") : text("  bnez t0, .Lfalse"));
                            else out.Emit(arm ? text("  cbz x9, .Lfalse") : text("  beqz t0, .Lfalse"));
                        }
                        out.Number(i);
                        out.Put(10);
                    }
                    Transfer(f, v, layout.invert[i] ? b.no : b.yes);
                    if (b.term == Term::Branch)
                    {
                        out.Emit(text(".Lfalse"));
                        out.Number(i);
                        out.Emit(text(":\n"));
                        Transfer(f, v, layout.invert[i] ? b.yes : b.no);
                    }
                }
            }
            out.Emit(text(".cfi_endproc\n.size "));
            out.Emit(f.name);
            out.Emit(text(", .-"));
            out.Emit(f.name);
            out.Put(10);
            return out.full ? Error::Limit : Error::Ok;
        }
    };
}
