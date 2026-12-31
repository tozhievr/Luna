/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Mir;
export import Skarn.Printer;

export namespace luna::skarn
{
    // A read-only, unit-stride loop with a single integer reduction.
    // Recognition depends on SSA edges, never on the spelling of a symbol.
    struct Reduction
    {
        Word initial = 0;
        unsigned lanes = 0;
        unsigned threshold = 0;
        bool eligible = false;

        auto Constant(const Function& f, Index id, Word bits) const noexcept -> bool
        {
            return f.nodes[id].op == Op::Const && f.info[id].immediate == bits;
        }

        auto Recognize(const Function& f, const Analysis& facts) noexcept -> bool
        {
            if (f.blocks != 3 || f.inputs != 3 || facts.writes || f.nodes[0].type != Type::Ptr
                || f.nodes[1].type != Type::I64 || f.nodes[2].type != Type::Memory) return false;
            const auto& entry = f.cfg[0];
            const auto& loop = f.cfg[1];
            const auto& exit = f.cfg[2];
            if (entry.term != Term::Branch || entry.yes.target != 1 || entry.no.target != 2
                || loop.term != Term::Branch || loop.yes.target != 1 || loop.no.target != 2
                || exit.term != Term::Return || loop.params != 2 || exit.params != 1
                || exit.value != exit.first || exit.tokens != 1 || exit.memory[0] != 2) return false;
            for (Index i = 0; i < f.count; ++i)
            {
                auto op = f.nodes[i].op;
                if (facts.secret[i] || (op != Op::Param && op != Op::Load && GetSpec(op).anchored)) return false;
            }
            const auto& enter = f.nodes[entry.value];
            if (enter.op != Op::Sgt || enter.a != 1 || !Constant(f, enter.b, 0)) return false;
            Index seed = entry.yes.args[1];
            if (!Constant(f, entry.yes.args[0], 0) || f.nodes[seed].op != Op::Const
                || entry.no.args[0] != seed) return false;
            Index index = loop.first;
            Index acc = index + 1;
            Index next = loop.yes.args[0];
            Index sum = loop.yes.args[1];
            if (loop.no.args[0] != sum) return false;
            const auto& step = f.nodes[next];
            const auto& cond = f.nodes[loop.value];
            if (step.op != Op::Add || step.a != index || !Constant(f, step.b, 1)
                || cond.op != Op::Slt || cond.a != next || cond.b != 1) return false;
            const auto& add = f.nodes[sum];
            if (add.op != Op::Add || (add.a != acc && add.b != acc)) return false;
            Index value = add.a == acc ? add.b : add.a;
            const auto& load = f.nodes[value];
            if (load.op != Op::Load || load.a != 2 || f.info[value].block != 1) return false;
            const auto& ptr = f.nodes[load.b];
            if (ptr.op != Op::Gep || ptr.a != 0 || ptr.b != index || f.info[load.b].immediate != 8) return false;
            for (Index i = 0; i < f.count; ++i)
                if (i != value && f.nodes[i].op == Op::Load) return false;
            initial = f.info[seed].immediate;
            return true;
        }

        auto Choose(const Function& f, const Analysis& facts, const Tuning& tune,
                    const Profile& profile, bool matched, Tier tier) noexcept -> void
        {
            lanes = 0;
            threshold = 0;
            eligible = false;
            if (tier < Tier::T2 || tune.isa < 3 || !Recognize(f, facts)) return;
            eligible = true;
            auto scalar = tune.Get(Form::AddLoad);
            auto vector = tune.Get(Form::VectorLoadAdd);
            auto wide = tune.Get(Form::WideLoadAdd);
            // Costs are expressed in hundredths of a cycle per instruction.
            unsigned scalar_tp = scalar.throughput ? scalar.throughput : 100;
            unsigned vector_tp = vector.throughput ? vector.throughput : 100;
            unsigned width = 4;
            if (tune.isa == 4 && (!tune.cpu || (wide.throughput && wide.throughput < vector_tp * 2)))
            {
                width = 8;
                vector_tp = wide.throughput ? wide.throughput : 100;
            }
            if (width * scalar_tp <= vector_tp) return;
            unsigned saving = width * scalar_tp - vector_tp;
            unsigned setup = width == 8 ? 1200u : 800u;
            unsigned batches = (setup + 2 * saving - 1) / (2 * saving);
            threshold = batches * 2 * width;
            if (matched && profile.edges[0].total && profile.edges[1].total < profile.edges[0].total * threshold)
                return;
            lanes = width;
        }

        auto Emit(const Function& f, Writer& w, bool windows) const noexcept -> Error
        {
            w.Emit(text(".intel_syntax noprefix\n.text\n.globl "));
            w.Emit(f.name);
            if (windows)
            {
                w.Put(10);
                w.Emit(f.name);
                w.Emit(text(":\n  endbr64\n  mov r10, rcx\n  mov r11, rdx\n"));
            }
            else
            {
                w.Emit(text("\n.type "));
                w.Emit(f.name);
                w.Emit(text(", @function\n"));
                w.Emit(f.name);
                w.Emit(text(":\n.cfi_startproc\n  endbr64\n  mov r10, rdi\n  mov r11, rsi\n"));
            }
            w.Emit(text("  mov rax, "));
            w.Number(initial);
            w.Emit(text("\n  xor ecx, ecx\n  test r11, r11\n  jle .Ldone\n  cmp r11, "));
            w.Number(threshold);
            w.Emit(text("\n  jl .Ltail\n  mov rdx, r11\n  and rdx, -"));
            w.Number(2 * lanes);
            w.Emit(text("\n  vpxor xmm0, xmm0, xmm0\n  vpxor xmm1, xmm1, xmm1\n.p2align 4\n.Lvectors:\n"));
            if (lanes == 8)
            {
                w.Emit(text("  vpaddq zmm0, zmm0, [r10+rcx*8]\n  vpaddq zmm1, zmm1, [r10+rcx*8+64]\n"));
            }
            else
            {
                w.Emit(text("  vpaddq ymm0, ymm0, [r10+rcx*8]\n  vpaddq ymm1, ymm1, [r10+rcx*8+32]\n"));
            }
            w.Emit(text("  add rcx, "));
            w.Number(2 * lanes);
            w.Emit(text("\n  cmp rcx, rdx\n  jb .Lvectors\n"));
            if (lanes == 8)
                w.Emit(text("  vpaddq zmm0, zmm0, zmm1\n  vextracti64x4 ymm1, zmm0, 1\n"));
            w.Emit(text("  vpaddq ymm0, ymm0, ymm1\n  vextracti128 xmm1, ymm0, 1\n"));
            w.Emit(text("  vpaddq xmm0, xmm0, xmm1\n  vpsrldq xmm1, xmm0, 8\n  vpaddq xmm0, xmm0, xmm1\n"));
            w.Emit(text("  vmovq rdx, xmm0\n  vzeroupper\n  add rax, rdx\n  cmp rcx, r11\n  je .Ldone\n"));
            w.Emit(text(".Ltail:\n  add rax, [r10+rcx*8]\n  inc rcx\n  cmp rcx, r11\n  jb .Ltail\n.Ldone:\n"));
            if (windows)
            {
                w.Emit(text("  ret\n"));
                return w.full ? Error::Limit : Error::Ok;
            }
            w.Emit(text("  ret\n.cfi_endproc\n.size "));
            w.Emit(f.name);
            w.Emit(text(", .-"));
            w.Emit(f.name);
            w.Emit(text("\n.section .note.GNU-stack,\"\",@progbits\n"));
            return w.full ? Error::Limit : Error::Ok;
        }
    };
}
