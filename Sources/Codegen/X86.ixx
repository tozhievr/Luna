/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Mir;
export import Skarn.Printer;

export namespace luna::skarn
{
    // A conditional jump can target the header itself when all loop
    // arguments already occupy the right locations. No edge code is lost.
    auto LoopEdge(const Function& f, const Version& v, Index block, slice<const Index> locations) noexcept -> Index
    {
        const auto& b = f.cfg[block];
        for (Index k = 0; k < 2; ++k)
        {
            const auto& e = k ? b.no : b.yes;
            if (e.target > block) continue;
            Index base = f.cfg[e.target].first;
            bool ready = true;
            for (Index j = 0; j < e.count; ++j)
                if (locations[base + j] != locations[v.rep[e.args[j]]]) ready = false;
            if (ready) return k;
        }
        return none;
    }

    auto Operation(Code code) noexcept -> Text
    {
        switch (code)
        {
            case Code::Add: return text("add");
            case Code::Sub: return text("sub");
            case Code::IMul: return text("imul");
            case Code::And: return text("and");
            case Code::Or: return text("or");
            case Code::Xor: return text("xor");
            case Code::Shl: return text("shl");
            case Code::Shr: return text("shr");
            case Code::Sar: return text("sar");
            case Code::SetE: return text("sete");
            case Code::SetNE: return text("setne");
            case Code::SetL: return text("setl");
            case Code::SetG: return text("setg");
            case Code::SetB: return text("setb");
            case Code::SetA: return text("seta");
            default: return Text{};
        }
    }

    struct X86
    {
        Tuning tune;
        Writer out;
        bool windows = false;
        slice<const Instruction> ops;
        slice<const Index> locations;

        auto Loc(Index id) noexcept -> void
        {
            if (Rematerialized(locations[id])) out.Number(ops[id].immediate);
            else Location(locations[id]);
        }

        auto Location(Index r) noexcept -> void
        {
            if (r < 4)
            {
                out.Put('r');
                out.Number(r + 8);
            }
            else if (r == 5) out.Emit(text("rdi"));
            else if (r == 4) out.Emit(text("rsi"));
            else
            {
                out.Emit(text("QWORD PTR [rbp-"));
                out.Number((r - registers + 1) * 8);
                out.Put(']');
            }
        }

        auto AddMemory(const Selected& m, Index read, Index add) noexcept -> void
        {
            const auto& address = m.ops[read];
            const auto& op = m.ops[add];
            Index input = op.a == read ? op.b : op.a;
            Index dst = locations[add];
            // A two-address add must not overwrite the base or index
            // before evaluating the memory operand.
            if (dst < registers && locations[address.a] < registers && dst != locations[address.a]
                && (address.b == none || (locations[address.b] < registers && dst != locations[address.b])))
            {
                if (locations[input] != dst)
                {
                    out.Emit(text("  mov "));
                    Loc(add);
                    out.Emit(text(", "));
                    Loc(input);
                    out.Put(10);
                }
                out.Emit(text("  add "));
                Loc(add);
                out.Emit(text(", ["));
                Loc(address.a);
                if (address.b != none)
                {
                    out.Put('+');
                    Loc(address.b);
                    out.Put('*');
                    out.Number(address.immediate);
                }
                out.Emit(text("]\n"));
                return;
            }
            out.Emit(text("  mov rax, "));
            Loc(input);
            out.Emit(text("\n  mov rcx, "));
            Loc(address.a);
            if (address.b == none) out.Emit(text("\n  add rax, [rcx]\n"));
            else
            {
                out.Emit(text("\n  mov rdx, "));
                Loc(address.b);
                out.Emit(text("\n  add rax, [rcx+rdx*"));
                out.Number(address.immediate);
                out.Emit(text("]\n"));
            }
            out.Emit(text("  mov "));
            Loc(add);
            out.Emit(text(", rax\n"));
        }

        auto Branch(const Instruction& op, bool invert) noexcept -> void
        {
            if (!Rematerialized(locations[op.a]) && (locations[op.a] < registers || locations[op.b] < registers))
            {
                out.Emit(text("  cmp "));
                Loc(op.a);
                out.Emit(text(", "));
            }
            else
            {
                out.Emit(text("  mov rax, "));
                Loc(op.a);
                out.Emit(text("\n  cmp rax, "));
            }
            Loc(op.b);
            out.Emit(text("\n  "));
            if (op.code == Code::SetE) out.Emit(invert ? text("je") : text("jne"));
            if (op.code == Code::SetNE) out.Emit(invert ? text("jne") : text("je"));
            if (op.code == Code::SetL) out.Emit(invert ? text("jl") : text("jge"));
            if (op.code == Code::SetG) out.Emit(invert ? text("jg") : text("jle"));
            if (op.code == Code::SetB) out.Emit(invert ? text("jb") : text("jae"));
            if (op.code == Code::SetA) out.Emit(invert ? text("ja") : text("jbe"));
        }

        auto GetInstruction(Index id, const Instruction& op) noexcept -> void
        {
            Code c = op.code;
            if (c == Code::Skip || Rematerialized(locations[id])) return;
            if (c == Code::Mov && locations[id] < registers)
            {
                out.Emit(text("  mov "));
                Loc(id);
                out.Emit(text(", "));
                out.Number(op.immediate);
                out.Put(10);
                return;
            }
            if (tune.Bmi(c))
            {
                if (Rematerialized(locations[op.a]))
                {
                    out.Emit(text("  mov rcx, "));
                    Loc(op.a);
                    out.Put(10);
                }
                out.Emit(text("  mov rax, "));
                Loc(op.b);
                out.Emit(text("\n  "));
                out.Emit(Operation(c));
                out.Emit(text("x rax, "));
                if (Rematerialized(locations[op.a])) out.Emit(text("rcx"));
                else Loc(op.a);
                out.Emit(text(", rax\n  mov "));
                Loc(id);
                out.Emit(text(", rax\n"));
                return;
            }
            if (c == Code::Add && locations[id] < registers && locations[op.a] < registers
                && (op.b == none || locations[op.b] < registers))
            {
                out.Emit(text("  lea "));
                Loc(id);
                out.Emit(text(", ["));
                Loc(op.a);
                out.Put('+');
                if (op.b == none) out.Number(op.immediate);
                else Loc(op.b);
                out.Emit(text("]\n"));
                return;
            }
            out.Emit(text("  mov rax, "));
            if (c == Code::Mov) out.Number(op.immediate);
            else Loc(op.a);
            out.Put(10);
            if (c == Code::Read && op.b != none)
            {
                out.Emit(text("  mov rcx, "));
                Loc(op.b);
                out.Emit(text("\n  mov rax, [rax+rcx*"));
                out.Number(op.immediate);
                out.Emit(text("]\n"));
            }
            else if (c == Code::Read) out.Emit(text("  mov rax, [rax]\n"));
            else if ((c == Code::Add || c == Code::Sub) && op.b == none)
            {
                out.Emit(c == Code::Add ? text("  add rax, ") : text("  sub rax, "));
                out.Number(op.immediate);
                out.Put(10);
            }
            else if (c != Code::Mov)
            {
                out.Emit(text("  mov rcx, "));
                Loc(op.b);
                out.Put(10);
                if (c == Code::Write)
                {
                    out.Emit(text("  mov [rax], rcx\n"));
                    return;
                }
                if (c == Code::Address)
                {
                    if (op.immediate == 1 || op.immediate == 2 || op.immediate == 4 || op.immediate == 8)
                    {
                        out.Emit(text("  lea rax, [rax+rcx*"));
                        out.Number(op.immediate);
                        out.Emit(text("]\n"));
                    }
                    else
                    {
                        out.Emit(text("  mov rdx, "));
                        out.Number(op.immediate);
                        out.Emit(text("\n  imul rcx, rdx\n  add rax, rcx\n"));
                    }
                }
                else if (c == Code::UAddSat)
                    out.Emit(text("  add rax, rcx\n  sbb rdx, rdx\n  or rax, rdx\n"));
                else if (c == Code::USubSat)
                    out.Emit(text("  sub rax, rcx\n  sbb rdx, rdx\n  not rdx\n  and rax, rdx\n"));
                else if (c == Code::SAddSat || c == Code::SSubSat)
                {
                    out.Emit(text("  movabs rdx, 0x7fffffffffffffff\n  bt rax, 63\n  adc rdx, 0\n"));
                    out.Emit(c == Code::SAddSat ? text("  add rax, rcx\n") : text("  sub rax, rcx\n"));
                    out.Emit(text("  cmovo rax, rdx\n"));
                }
                else if (c == Code::Div) out.Emit(text("  xor edx, edx\n  div rcx\n"));
                else if (c >= Code::SetE && c <= Code::SetA)
                {
                    out.Emit(text("  cmp rax, rcx\n  "));
                    out.Emit(Operation(c));
                    out.Emit(text(" al\n  movzx eax, al\n"));
                }
                else
                {
                    out.Emit(text("  "));
                    out.Emit(Operation(c));
                    if (c >= Code::Shl && c <= Code::Sar) out.Emit(text(" rax, cl\n"));
                    else out.Emit(text(" rax, rcx\n"));
                }
            }
            out.Emit(text("  mov "));
            Loc(id);
            out.Emit(text(", rax\n"));
        }

        auto Transfer(const Function& f, const Version& v, const Edge& e, Index next = none) noexcept -> void
        {
            Index base = f.cfg[e.target].first;
            if (Direct(v, e, base, locations))
            {
                for (Index i = 0; i < e.count; ++i)
                {
                    Index src = v.rep[e.args[i]];
                    Index dst = base + i;
                    if (locations[src] == locations[dst]) continue;
                    if (locations[src] >= registers && locations[dst] >= registers)
                    {
                        out.Emit(text("  mov rax, "));
                        Loc(src);
                        out.Emit(text("\n  mov "));
                        Loc(dst);
                        out.Emit(text(", rax\n"));
                    }
                    else
                    {
                        out.Emit(text("  mov "));
                        Loc(dst);
                        out.Emit(text(", "));
                        Loc(src);
                        out.Put(10);
                    }
                }
                if (next == e.target) return;
                out.Emit(text("  jmp .Lblock"));
                out.Number(e.target);
                out.Put(10);
                return;
            }
            if (windows)
            {
                // Keep RSP fixed outside the prologue for Win64 unwind.
                for (unsigned i = 0; i < e.count; ++i)
                {
                    if (locations[base + i] == none) continue;
                    out.Emit(text("  mov rax, "));
                    Loc(v.rep[e.args[i]]);
                    out.Emit(text("\n  mov [rsp+"));
                    out.Number(i * 8);
                    out.Emit(text("], rax\n"));
                }
                for (unsigned i = 0; i < e.count; ++i)
                {
                    if (locations[base + i] == none) continue;
                    out.Emit(text("  mov rax, [rsp+"));
                    out.Number(i * 8);
                    out.Emit(text("]\n  mov "));
                    Loc(base + i);
                    out.Emit(text(", rax\n"));
                }
                if (next == e.target) return;
                out.Emit(text("  jmp .Lblock"));
                out.Number(e.target);
                out.Put(10);
                return;
            }
            for (unsigned i = 0; i < e.count; ++i)
            {
                if (locations[base + i] == none || base + i == v.rep[e.args[i]]) continue;
                out.Emit(text("  push "));
                Loc(v.rep[e.args[i]]);
                out.Put(10);
            }
            for (unsigned j = e.count; j; --j)
            {
                unsigned i = j - 1;
                if (locations[base + i] == none || base + i == v.rep[e.args[i]]) continue;
                out.Emit(text("  pop "));
                Loc(base + i);
                out.Put(10);
            }
            if (next == e.target) return;
            out.Emit(text("  jmp .Lblock"));
            out.Number(e.target);
            out.Put(10);
        }

        auto Gpr(Register reg) noexcept -> void
        {
            if (reg == Register::Rdi) out.Emit(text("rdi"));
            else if (reg == Register::Rsi) out.Emit(text("rsi"));
            else if (reg == Register::Rdx) out.Emit(text("rdx"));
            else if (reg == Register::Rcx) out.Emit(text("rcx"));
            else if (reg == Register::R8) out.Emit(text("r8"));
            else if (reg == Register::R9) out.Emit(text("r9"));
        }

        auto Preserve(Index mask, Index slot, bool restore) noexcept -> void
        {
            for (Index r = 0; r < registers; ++r)
            {
                if (!(mask & (1u << r))) continue;
                out.Emit(text("  mov "));
                Location(restore ? r : registers + slot);
                out.Emit(text(", "));
                Location(restore ? registers + slot : r);
                out.Put(10);
                ++slot;
            }
        }

        auto Call(const CallSite& site, const Version& v, const AbiPlan& abi, Index id, Type result, Index mask, Index slot) noexcept -> void
        {
            Preserve(mask, slot, false);
            for (Index i = 0; i < site.count; ++i)
            {
                auto arg = abi.arguments[i];
                if (arg.reg == Register::Stack)
                {
                    out.Emit(text("  mov rax, "));
                    Loc(v.rep[site.args[i]]);
                    out.Emit(text("\n  mov [rsp+"));
                    out.Number(arg.offset);
                    out.Emit(text("], rax\n"));
                }
                else
                {
                    out.Emit(text("  mov "));
                    Gpr(arg.reg);
                    out.Emit(text(", "));
                    Loc(v.rep[site.args[i]]);
                    out.Put(10);
                }
            }
            out.Emit(text("  call "));
            out.Emit(site.symbol);
            if (result == Type::I1) out.Emit(text("\n  and eax, 1"));
            out.Emit(text("\n  mov "));
            Loc(id);
            out.Emit(text(", rax\n"));
            Preserve(mask, slot, true);
        }

        auto WindowsEntry(Text name, unsigned frame) noexcept -> void
        {
            out.Emit(text("\n.seh_proc "));
            out.Emit(name);
            out.Put(10);
            out.Emit(name);
            out.Emit(text(":\n  endbr64\n  push rbp\n.seh_pushreg rbp\n  push rdi\n.seh_pushreg rdi\n"));
            out.Emit(text("  push rsi\n.seh_pushreg rsi\n  mov rbp, rsp\n"));
            while (frame)
            {
                unsigned chunk = frame > 4096 ? 4096 : frame;
                out.Emit(text("  sub rsp, "));
                out.Number(chunk);
                out.Emit(text("\n.seh_stackalloc "));
                out.Number(chunk);
                out.Put(10);
                if (chunk == 4096) out.Emit(text("  test byte ptr [rsp], 0\n"));
                frame -= chunk;
            }
            out.Emit(text(".seh_endprologue\n"));
        }

        auto Encode(const Function& f, const Version& v, const Selected& m, const Allocated& a, const Layout& layout, const AbiPlan& abi) noexcept -> Error
        {
            tune = m.tune;
            ops.bind(m.ops);
            locations.bind(a.locations);
            out.Emit(text(".intel_syntax noprefix\n.text\n.globl "));
            out.Emit(f.name);
            windows = abi.target == Target::Win64;
            unsigned frame = abi.GetFrame(a.slots);
            if (windows)
            {
                WindowsEntry(f.name, frame);
            }
            else
            {
                out.Emit(text("\n.type "));
                out.Emit(f.name);
                out.Emit(text(", @function\n"));
                out.Emit(f.name);
                out.Emit(text(":\n.cfi_startproc\n  endbr64\n  push rbp\n.cfi_def_cfa_offset 16\n.cfi_offset rbp,-16\n  mov rbp, rsp\n.cfi_def_cfa_register rbp\n"));
                if (frame)
                {
                    out.Emit(text("  sub rsp, "));
                    out.Number(frame);
                    out.Put(10);
                }
            }
            for (Index i = 0; i < f.inputs; ++i)
            {
                const auto& arg = abi.inputs[i];
                if (arg.reg == Register::None) continue;
                if (!windows && locations[i] < registers && f.nodes[i].type != Type::I1) continue;
                out.Emit(text("  mov rax, "));
                if (arg.reg != Register::Stack) Gpr(arg.reg);
                else
                {
                    out.Emit(text("[rbp+"));
                    out.Number(arg.offset + abi.saved);
                    out.Put(']');
                }
                if (f.nodes[i].type == Type::I1) out.Emit(text("\n  and eax, 1"));
                out.Emit(text("\n  mov "));
                Loc(i);
                out.Emit(text(", rax\n"));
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
                    if (m.order.test[i] == id) continue;
                    if (m.ops[id].code == Code::Call)
                    {
                        Call(f.sites[f.nodes[id].b], v, abi, id, f.nodes[id].type, a.frames.masks[f.nodes[id].b], a.slots - a.frames.width);
                        continue;
                    }
                    if (m.order.add_memory[id])
                    {
                        ++pos;
                        AddMemory(m, id, m.order.ids[pos]);
                    }
                    else GetInstruction(id, m.ops[id]);
                }
                if (b.term == Term::Unreachable) out.Emit(text("  ud2\n"));
                else if (b.term == Term::Return)
                {
                    out.Emit(text("  mov rax, "));
                    Loc(v.rep[b.value]);
                    out.Put(10);
                    if (i + 1 != f.blocks) out.Emit(text("  jmp .Lreturn\n"));
                }
                else
                {
                    if (b.term == Term::Jump)
                    {
                        Transfer(f, v, b.yes, i + 1);
                        continue;
                    }
                    Index back = m.flow.enabled ? LoopEdge(f, v, i, locations) : none;
                    bool invert = back == none ? layout.invert[i] : back == 0;
                    if (m.order.test[i] != none) Branch(m.ops[m.order.test[i]], invert);
                    else
                    {
                        out.Emit(text("  mov rax, "));
                        Loc(v.rep[b.value]);
                        out.Emit(text("\n  test rax, rax\n  "));
                        out.Emit(invert ? text("jne") : text("je"));
                    }
                    const auto& taken = invert ? b.yes : b.no;
                    const auto& fall = invert ? b.no : b.yes;
                    if (back != none)
                    {
                        out.Emit(text(" .Lblock"));
                        out.Number(taken.target);
                        out.Put(10);
                        Transfer(f, v, fall, i + 1);
                        continue;
                    }
                    out.Emit(text(" .Lfalse"));
                    out.Number(i);
                    out.Put(10);
                    Transfer(f, v, fall);
                    out.Emit(text(".Lfalse"));
                    out.Number(i);
                    out.Emit(text(":\n"));
                    Transfer(f, v, taken, i + 1);
                }
            }
            if (windows)
            {
                out.Emit(text(".Lreturn:\n  add rsp, "));
                out.Number(frame);
                out.Emit(text("\n  pop rsi\n  pop rdi\n  pop rbp\n  ret\n.seh_endproc\n"));
                return out.full ? Error::Limit : Error::Ok;
            }
            out.Emit(text(".Lreturn:\n  leave\n.cfi_def_cfa rsp,8\n.cfi_restore rbp\n  ret\n.cfi_endproc\n.size "));
            out.Emit(f.name);
            out.Emit(text(", .-"));
            out.Emit(f.name);
            out.Emit(text("\n.section .note.GNU-stack,\"\",@progbits\n"));
            return out.full ? Error::Limit : Error::Ok;
        }
    };
}
