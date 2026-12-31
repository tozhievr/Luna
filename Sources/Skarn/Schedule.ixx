/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Rewrite;
export import Skarn.Tuning;
export import Skarn.Abi;
export import Skarn.Search;

export namespace luna::skarn
{

    struct Instruction
    {
        Code code;
        Index a;
        Index b;
        Word immediate;
    };

    auto Pinned(Code code) noexcept -> bool
    {
        return code == Code::Call || code == Code::Read || code == Code::Write || code == Code::Div;
    }

    // Each instruction has at most two data operands. A terminator also
    // consumes its condition or result and up to two tuples of arguments.
    constexpr Index use_limit = 2 * value_limit + block_limit * (1 + 2 * arity_limit);

    struct Users
    {
        Index offsets[value_limit + 1];
        Index cursor[value_limit];
        Index users[use_limit];

        auto GetCount(Index id) const noexcept -> Index { return offsets[id + 1] - offsets[id]; }

        auto Add(Index id, Index user, bool fill) noexcept -> void
        {
            if (id == none) return;
            if (fill) users[cursor[id]++] = user;
            else ++offsets[id + 1];
        }

        auto Scan(const Function& f, const Version& v, slice<const Instruction> ops, bool fill) noexcept -> void
        {
            for (Index i = 0; i < f.count; ++i)
            {
                Add(ops[i].a, i, fill);
                Add(ops[i].b, i, fill);
            }
            for (Index k = 0; k < f.blocks; ++k)
            {
                const auto& b = f.cfg[k];
                if (b.term == Term::Return || b.term == Term::Branch) Add(v.rep[b.value], none, fill);
                for (unsigned j = 0; j < Successors(b.term); ++j)
                {
                    const auto& e = j ? b.no : b.yes;
                    for (unsigned i = 0; i < e.count; ++i) Add(v.rep[e.args[i]], none, fill);
                }
            }
        }

        auto Build(const Function& f, const Version& v, slice<const Instruction> ops) noexcept -> void
        {
            for (Index i = 0; i <= f.count; ++i) offsets[i] = 0;
            Scan(f, v, ops, false);
            for (Index i = 0; i < f.count; ++i)
            {
                cursor[i] = offsets[i];
                offsets[i + 1] += offsets[i];
            }
            Scan(f, v, ops, true);
        }
    };

    struct Order
    {
        Index ids[value_limit];
        Index position[value_limit];
        unsigned moved;
        unsigned exact;
        unsigned beam;
        unsigned improved;
        unsigned folded;
        unsigned literals;
        unsigned fused_reads;
        unsigned fused_tests;
        bool add_memory[value_limit];
        Index test[block_limit];

        auto Reset(Index count) noexcept -> void
        {
            moved = 0;
            exact = 0;
            beam = 0;
            improved = 0;
            folded = 0;
            literals = 0;
            fused_reads = 0;
            fused_tests = 0;
            for (Index i = 0; i < block_limit; ++i) test[i] = none;
            for (Index i = 0; i < count; ++i)
            {
                add_memory[i] = false;
                ids[i] = i;
                position[i] = i;
            }
        }
    };

    struct Scheduler
    {
        Tuning tune;
        Search search;
        Word hot;
        Users uses;
        Index height[value_limit];
        Index waiting[value_limit];
        Index ready[value_limit];
        Index remaining[value_limit];

        auto Fold(const Function& f, const Version& v, slice<Instruction> ops,
                  Order& order, Target target) noexcept -> void
        {
            slice<const Instruction> view;
            view.prefix(ops, f.count);
            uses.Build(f, v, view);
            for (Index i = 0; i < f.count; ++i)
            {
                auto& inst = ops[i];
                if (inst.code == Code::Add || inst.code == Code::Sub)
                {
                    Index literal = inst.b;
                    if (inst.code == Code::Add && ops[inst.a].code == Code::Mov) literal = inst.a;
                    Word limit = 2147483647ull;
                    if (target == Target::AArch64) limit = 4095;
                    if (target == Target::RV64) limit = 2047;
                    if (ops[literal].code == Code::Mov && uses.GetCount(literal) == 1
                        && ops[literal].immediate <= limit && !f.info[literal].secret)
                    {
                        if (literal == inst.a) inst.a = inst.b;
                        inst.b = none;
                        inst.immediate = ops[literal].immediate;
                        ops[literal].code = Code::Skip;
                        ++order.literals;
                    }
                    continue;
                }
                // An indexed load encodes the scale in the immediate slot.
                // Keep explicit field widths intact for typed accesses.
                if (target == Target::RV64 || inst.code != Code::Read || inst.immediate) continue;
                Index id = inst.a;
                auto& address = ops[id];
                if (address.code != Code::Address || uses.GetCount(id) != 1
                    || f.info[id].block != f.info[i].block) continue;
                Word scale = address.immediate;
                if (scale != 1 && scale != 8 && (!GetX86(target) || (scale != 2 && scale != 4))) continue;
                // Keep the read at its original memory position. Only the
                // address computation disappears, extending its inputs' lives.
                inst.a = address.a;
                inst.b = address.b;
                inst.immediate = scale;
                address.code = Code::Skip;
                address.a = none;
                address.b = none;
                ++order.folded;
            }
        }

        auto Priority(const Instruction& op, Index id) const noexcept -> unsigned
        {
            unsigned score = height[id] * 4;
            if (op.a != none && remaining[op.a] == 1) ++score;
            if (op.b != none && remaining[op.b] == 1) ++score;
            return score;
        }

        // Bounded ready lists keep quadratic work local even in large
        // straight-line blocks. Inputs outside the window are already ready.
        auto Window(slice<const Instruction> ops, Order& order, Index first, Index end, Index prefer) noexcept -> bool
        {
            Index count = 0;
            for (Index k = end; k > first; --k)
            {
                Index i = k - 1;
                const auto& op = ops[i];
                waiting[i] = 0;
                if (op.a != none && op.a >= first) ++waiting[i];
                if (op.b != none && op.b >= first) ++waiting[i];
                if (!waiting[i]) ready[count++] = i;
                unsigned longest = 0;
                for (Index j = uses.offsets[i]; j < uses.offsets[i + 1]; ++j)
                {
                    Index user = uses.users[j];
                    if (user < end && height[user] > longest) longest = height[user];
                }
                height[i] = longest + tune.Latency(op.code);
            }
            for (Index pos = first; pos < end; ++pos)
            {
                if (!count) return false;
                Index best = 0;
                for (Index j = 1; j < count; ++j)
                {
                    auto a = Priority(ops[ready[j]], ready[j]);
                    auto b = Priority(ops[ready[best]], ready[best]);
                    if (a > b || (a == b && ready[j] < ready[best])) best = j;
                }
                if (pos == first && prefer != none)
                    for (Index j = 0; j < count; ++j)
                        if (ready[j] == prefer) best = j;
                Index id = ready[best];
                ready[best] = ready[--count];
                order.ids[pos] = id;
                order.position[id] = pos;
                if (id != pos) ++order.moved;
                if (ops[id].a != none) --remaining[ops[id].a];
                if (ops[id].b != none) --remaining[ops[id].b];
                for (Index j = uses.offsets[id]; j < uses.offsets[id + 1]; ++j)
                {
                    Index user = uses.users[j];
                    if (user < end && !--waiting[user]) ready[count++] = user;
                }
            }
            return true;
        }

        auto Explore(slice<const Instruction> ops, Order& order, Index first, Index end) noexcept -> void
        {
            if (!search.budget) return;
            Index ids[search_limit];
            Index positions[search_limit];
            Index local[64];
            Index count = 0;
            for (Index pos = first; pos < end; ++pos)
            {
                Index id = order.ids[pos];
                if (ops[id].code == Code::Skip) continue;
                if (count == search_limit) return;
                ids[count] = id;
                positions[count] = pos;
                local[id - first] = count++;
            }
            if (count < 3) return;
            search.size = count;
            Index baseline = 0;
            for (Index i = 0; i < count; ++i)
            {
                Index id = ids[i];
                search.dependencies[i] = 0;
                search.users[i] = 0;
                search.priority[i] = height[id];
                for (Index j = uses.offsets[id]; j < uses.offsets[id + 1]; ++j)
                {
                    Index user = uses.users[j];
                    if (user >= end || user < first) search.users[i] |= 1u << search_limit;
                    else
                    {
                        if (ops[user].code == Code::Skip) return;
                        Index k = local[user - first];
                        if (k <= i) return;
                        search.users[i] |= 1u << k;
                    }
                }
                for (Index j = 0; j < i; ++j)
                    if (search.users[j] & (1u << i)) search.dependencies[i] |= 1u << j;
            }
            for (Index i = 0; i < count; ++i)
                baseline += search.Step((1u << (i + 1)) - 1, i, i);
            Index score = search.Solve();
            if (score == none) return;
            if (count <= exact_limit) ++order.exact;
            else ++order.beam;
            if (score >= baseline) return;
            ++order.improved;
            for (Index i = 0; i < count; ++i)
            {
                Index id = ids[search.answer[i]];
                Index pos = positions[i];
                if (order.ids[pos] != pos) --order.moved;
                order.ids[pos] = id;
                order.position[id] = pos;
                if (id != pos) ++order.moved;
            }
        }

        auto Run(const Function& f, const Version& v, slice<Instruction> ops,
                 Order& order, Target target) noexcept -> bool
        {
            search.budget = 32768;
            Fold(f, v, ops, order, target);
            slice<const Instruction> view;
            view.prefix(ops, f.count);
            uses.Build(f, v, view);
            for (Index i = 0; i < f.count; ++i) remaining[i] = uses.GetCount(i);
            for (Index k = 0; k < f.blocks; ++k)
            {
                const auto& b = f.cfg[k];
                Index first = b.first + b.params;
                while (first < b.end)
                {
                    if (Pinned(ops[first].code))
                    {
                        if (ops[first].a != none) --remaining[ops[first].a];
                        if (ops[first].b != none) --remaining[ops[first].b];
                        ++first;
                        continue;
                    }
                    Index end = first + 1;
                    while (end < b.end && end - first < 64 && !Pinned(ops[end].code)) ++end;
                    Index prefer = none;
                    if (GetX86(target) && first > b.first + b.params
                        && ops[first - 1].code == Code::Read && !f.info[first - 1].immediate && uses.GetCount(first - 1) == 1)
                    {
                        Index user = uses.users[uses.offsets[first - 1]];
                        if (user >= first && user < end && ops[user].code == Code::Add && ops[user].b != none) prefer = user;
                    }
                    if (!Window(view, order, first, end, prefer)) return false;
                    if ((hot & Bit(k)) && prefer == none) Explore(view, order, first, end);
                    // The folded read never crosses another operation.
                    if (prefer != none && order.ids[first] == prefer)
                    {
                        order.add_memory[first - 1] = true;
                        ++order.fused_reads;
                    }
                    first = end;
                }
                if (b.term == Term::Branch && b.end > b.first + b.params)
                {
                    Index id = v.rep[b.value];
                    Index end = b.end;
                    while (end > b.first + b.params && ops[order.ids[end - 1]].code == Code::Skip) --end;
                    if (end > b.first + b.params && order.ids[end - 1] == id && uses.GetCount(id) == 1
                        && ops[id].code >= Code::SetE && ops[id].code <= Code::SetA)
                    {
                        order.test[k] = id;
                        ++order.fused_tests;
                    }
                }
            }
            return true;
        }
    };
}
