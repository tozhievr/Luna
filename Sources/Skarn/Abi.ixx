/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Sysv;
export import Skarn.Win64;
export import Skarn.Aapcs64;
export import Skarn.Lp64;

export namespace luna::skarn
{
    struct AbiPlan
    {
        Target target = Target::X86_64;
        Argument inputs[signature_limit];
        Argument arguments[signature_limit];
        Index shadow;
        Index stack;
        Index outgoing;
        Index copies;
        Index saved;

        auto Classify(Index i) const noexcept -> Argument
        {
            if (target == Target::X86_64) return SysvArgument(i);
            if (target == Target::Win64) return Win64Argument(i);
            if (target == Target::AArch64) return Aapcs64Argument(i);
            return Lp64Argument(i);
        }

        auto GetFrame(Index slots) const noexcept -> Index
        {
            // Edge snapshots and outgoing arguments are never live together.
            Index scratch = outgoing > copies ? outgoing : copies;
            return (slots * 8 + scratch + 15) & ~15u;
        }

        auto Build(const Function& f, Target machine) noexcept -> bool
        {
            if (f.inputs > signature_limit || f.calls > call_limit || f.blocks > block_limit
                || machine > Target::Win64) return false;
            target = machine;
            shadow = target == Target::Win64 ? 32u : 0u;
            saved = GetX86(target) ? (target == Target::Win64 ? 32u : 16u) : (f.calls ? 16u : 0u);
            stack = shadow;
            outgoing = f.calls ? shadow : 0u;
            copies = 0;
            for (Index i = 0; i < signature_limit; ++i) arguments[i] = Classify(i);
            Index slot = 0;
            for (Index i = 0; i < f.inputs; ++i)
            {
                inputs[i] = Argument{};
                if (f.nodes[i].type == Type::Memory) continue;
                if (f.nodes[i].type != Type::Ptr && f.nodes[i].type != Type::I64
                    && f.nodes[i].type != Type::I1) return false;
                inputs[i] = arguments[slot++];
                if (inputs[i].reg == Register::Stack) stack += 8;
            }
            for (Index i = 0; i < f.calls; ++i)
            {
                Index n = f.sites[i].count;
                if (n > signature_limit) return false;
                if (!n || arguments[n - 1].reg != Register::Stack) continue;
                Index end = arguments[n - 1].offset + 8;
                if (outgoing < end) outgoing = end;
            }
            if (target != Target::X86_64)
                for (Index i = 0; i < f.blocks; ++i)
                    if (copies < f.cfg[i].params * 8) copies = f.cfg[i].params * 8;
            return true;
        }
    };
}
