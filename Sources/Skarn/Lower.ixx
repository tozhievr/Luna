/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Codegen.X86;
export import Codegen.Risc;
export import Skarn.Strategy;
export import Codegen.Reduction;

export namespace luna::skarn
{
    struct LowerDriver
    {
        Analysis analysis;
        Profile profile;
        Layout layout;
        Version version;
        AbiPlan abi;
        Tuning tuning;
        Reduction reduction;
        Scheduler scheduler;
        Selected selected;
        Allocated allocated;
        Strategy strategy;

        auto Prepare(const Function& f, Tier tier, Target target = Target::X86_64) noexcept -> Error
        {
            auto code = analysis.Verify(f);
            if (code != Error::Ok) return code;
            if (!abi.Build(f, target)) return Error::Unsupported;
            if (GetX86(target)) scheduler.tune = tuning;
            else scheduler.tune = Tuning{};
            layout.GetPlan(f, profile, analysis, tier >= Tier::T2);
            reduction.Choose(f, analysis, scheduler.tune, profile, layout.matched, tier);
            version.Prepare(f, analysis, tier);
            scheduler.hot = 0;
            if (tier == Tier::T3 && layout.matched)
                for (Index i = 0; i < f.blocks; ++i)
                    if (profile.edges[i].total >= 8) scheduler.hot |= Bit(i);
            code = selected.Lower(f, version, tier, abi, scheduler, analysis);
            if (code != Error::Ok) return code;
            return strategy.Choose(f, selected, layout, profile, tier, allocated);
        }

        auto Compile(const Function& f, Tier tier, Writer& output, Target target = Target::X86_64) noexcept -> Error
        {
            auto error = Prepare(f, tier, target);
            if (error != Error::Ok) return error;
            if (!GetX86(target))
            {
                Risc risc{};
                risc.arm = target == Target::AArch64;
                risc.out.bytes = output.bytes;
                error = risc.Encode(f, version, selected, allocated, layout, abi);
                if (error == Error::Ok) output = risc.out;
                return error;
            }
            if (reduction.lanes) return reduction.Emit(f, output, target == Target::Win64);
            X86 backend{};
            backend.out.bytes = output.bytes;
            error = backend.Encode(f, version, selected, allocated, layout, abi);
            if (error == Error::Ok) output = backend.out;
            return error;
        }

        auto Explain(const Function& f, Writer& output) const noexcept -> void
        {
            if (abi.target == Target::Win64) output.Emit(text("abi win64\n"));
            output.Emit(text("cpu "));
            output.Emit(uops::Name(selected.tune.cpu));
            output.Put(10);
            if (reduction.eligible)
            {
                output.Emit(text("reduction lanes "));
                output.Number(reduction.lanes);
                output.Emit(text(" threshold "));
                output.Number(reduction.threshold);
                output.Put(10);
            }
            output.Emit(layout.matched ? text("profile matched\n") : text("profile static\n"));
            for (Index i = 0; i < f.blocks; ++i)
            {
                if (f.cfg[i].term != Term::Branch) continue;
                output.Emit(f.cfg[i].label);
                output.Emit(text(" probability/65536 "));
                output.Number(layout.probability[i].mean);
                output.Emit(layout.invert[i] ? text(" false-first\n") : text(" true-first\n"));
            }
            if (strategy.snapshot.samples)
            {
                output.Emit(text("snapshot samples "));
                output.Number(strategy.snapshot.samples);
                output.Put(10);
            }
            if (strategy.baseline)
            {
                output.Emit(text("allocation costs "));
                output.Number(strategy.baseline);
                output.Put(32);
                output.Number(strategy.alternative);
                output.Emit(strategy.evicted ? text(" evict\n") : text(" baseline\n"));
            }
            if (selected.order.exact || selected.order.beam)
            {
                output.Emit(text("exact windows "));
                output.Number(selected.order.exact);
                output.Emit(text(" beam windows "));
                output.Number(selected.order.beam);
                output.Emit(text(" improved "));
                output.Number(selected.order.improved);
                output.Put(10);
            }
            output.Emit(text("folded addresses "));
            output.Number(selected.order.folded);
            output.Emit(text("\nimmediate operands "));
            output.Number(selected.order.literals);
            output.Emit(text("\nreordered instructions "));
            output.Number(selected.order.moved);
            output.Emit(text("\nfused loads "));
            output.Number(selected.order.fused_reads);
            output.Emit(text("\nfused branches "));
            output.Number(selected.order.fused_tests);
            output.Emit(text("\nchanges "));
            output.Number(version.changes);
            output.Emit(text("\nloop registers "));
            output.Number(allocated.loop_registers);
            output.Emit(text("\nslots "));
            output.Number(allocated.slots);
            output.Emit(text("\nspills "));
            output.Number(allocated.spills);
            output.Emit(text("\nrematerialized "));
            output.Number(allocated.remats);
            output.Emit(text("\ncall slots "));
            output.Number(allocated.frames.width);
            output.Put(10);
            for (Index i = 0; i < f.count; ++i)
            {
                output.GetId(i);
                output.Put(' ');
                output.Emit(Mnemonic(f.nodes[i].op));
                if (selected.tune.cpu && selected.ops[i].code != Code::Skip)
                {
                    auto timing = selected.tune.Get(selected.tune.GetForm(selected.ops[i].code));
                    if (timing.Score())
                    {
                        output.Emit(text(" latency="));
                        output.Number(selected.tune.Latency(selected.ops[i].code));
                        output.Emit(text(" tp/100="));
                        output.Number(timing.throughput);
                        output.Emit(text(" uops="));
                        output.Number(timing.micro_ops);
                    }
                    else output.Emit(text(" generic-cost"));
                }
                auto rule = version.rules[i];
                if (rule == Rule::Original) output.Emit(text(" original"));
                if (rule == Rule::Constant) output.Emit(text(" constant"));
                if (rule == Rule::Dead) output.Emit(text(" dead"));
                if (rule == Rule::Neutral) output.Emit(text(" neutral"));
                if (rule == Rule::Freeze) output.Emit(text(" freeze"));
                if (rule == Rule::Symbolic) output.Emit(text(" affine"));
                if (rule == Rule::Common) output.Emit(text(" common"));
                if (version.rep[i] != i)
                {
                    output.Emit(text(" -> "));
                    output.GetId(version.rep[i]);
                }
                output.Put(10);
            }
        }
    };
}
