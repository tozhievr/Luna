/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Memory;

export namespace luna::skarn
{
    auto Bit(Index b) noexcept -> Word { return 1ull << b; }

    struct Analysis
    {
        Word dom[block_limit];
        Word preds[block_limit];
        bool secret[value_limit];
        MemoryFlow memory;
        bool writes = false;

        auto Valid(const Function& f, Index use, Index block, Index end, Type type) const noexcept -> bool
        {
            return use < end && f.nodes[use].type == type && (dom[block] & Bit(f.info[use].block));
        }

        auto Verify(const Function& f) noexcept -> Error
        {
            if (!f.blocks || f.blocks > block_limit || f.count > value_limit || f.inputs > signature_limit
                || f.inputs > f.count || f.cfg[0].params) return Error::Limit;
            if (!SymbolName(f.name) || f.calls > call_limit) return Error::Syntax;
            if (f.localBytes > local_byte_limit || f.localBytes % 4) return Error::Limit;
            if (!Scalar(f.result)) return Error::TypeMismatch;
            Index definitions[call_limit];
            unsigned calls = 0;
            writes = false;
            Index effects = 0;
            for (Index i = 0; i < f.count; ++i)
            {
                const auto& n = f.nodes[i];
                if (n.op >= Op::Count || n.type == Type::Invalid || n.type > Type::Memory
                    || !ValidFlags(n.op, n.flags))
                    return Error::TypeMismatch;
                if (n.op == Op::Frame && (!f.info[i].immediate || f.info[i].immediate > f.localBytes
                    || f.info[i].immediate % 4 || !f.info[i].extra
                    || f.info[i].extra > f.info[i].immediate / 4)) return Error::InvalidMachine;
                if (n.op == Op::Element)
                {
                    // Frame offsets are cumulative. The extent of a direct
                    // local base must fit its own allocation, not earlier objects.
                    if (n.a >= i) return Error::Dominance;
                    auto extent = f.info[i].immediate;
                    auto width = f.info[i].extra;
                    bool member = width != none;
                    unsigned unit = member ? 1u : 4u;
                    if (!extent || extent > local_byte_limit / unit) return Error::InvalidMachine;
                    if (f.nodes[n.a].op == Op::Frame && extent * unit > f.info[n.a].extra * 4u)
                        return Error::InvalidMachine;
                    // Named fields carry their byte width. Check the entire
                    // range before lowering the address to a plain LEA.
                    if (member)
                    {
                        if (width != 1 && width != 2 && width != 4 && width != 8) return Error::InvalidMachine;
                        if (n.b >= i || f.nodes[n.b].op != Op::Const) return Error::InvalidMachine;
                        auto offset = f.info[n.b].immediate;
                        if (offset >= extent || width > extent - offset || offset % width) return Error::InvalidMachine;
                    }
                }
                if ((n.op == Op::Load || n.op == Op::Store) && f.info[i].immediate)
                {
                    if (n.b >= i) return Error::InvalidMachine;
                    auto width = f.info[i].immediate;
                    bool member = f.nodes[n.b].op == Op::Element && f.info[n.b].extra != none;
                    if (member ? width != f.info[n.b].extra : width != 4 && width != 1) return Error::InvalidMachine;
                }
                if (n.op == Op::Store) writes = true;
                if (n.op == Op::Call)
                {
                    if (n.b != calls || n.b >= f.calls || f.sites[n.b].count > signature_limit
                        || !SymbolName(f.sites[n.b].symbol)) return Error::TypeMismatch;
                    Index size = f.sites[n.b].tokens;
                    if (!size || size > class_limit || i + size >= f.count) return Error::Token;
                    for (Index k = 1; k <= size; ++k)
                        if (f.nodes[i + k].op != Op::CallMemory || f.nodes[i + k].a != i
                            || f.info[i].block != f.info[i + k].block) return Error::Token;
                    effects += size;
                    definitions[calls++] = i;
                    writes = true;
                }
                if (n.op == Op::CallMemory)
                {
                    if (!effects) return Error::Token;
                    --effects;
                }
                if (i < f.inputs && (n.op != Op::Param || f.info[i].block)) return Error::Dominance;
                secret[i] = f.info[i].secret;
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                preds[i] = 0;
                dom[i] = i ? ~0ull : 1ull;
            }
            Index at = f.inputs;
            for (Index i = 0; i < f.blocks; ++i)
            {
                const auto& b = f.cfg[i];
                if (b.first != at || b.end < at || b.end > f.count || b.params > arity_limit
                    || b.params > b.end - at || b.term > Term::Unreachable) return Error::Limit;
                for (; at < b.end; ++at)
                    if (f.info[at].block != i || (f.nodes[at].op == Op::Param) != (at < b.first + b.params))
                        return Error::Dominance;
                for (unsigned j = 0; j < Successors(b.term); ++j)
                {
                    const auto& e = j ? b.no : b.yes;
                    if (!e.target || e.target >= f.blocks || e.count != f.cfg[e.target].params)
                        return Error::TypeMismatch;
                    preds[e.target] |= Bit(i);
                }
            }
            if (calls != f.calls) return Error::TypeMismatch;
            if (at != f.count) return Error::Limit;
            if (!memory.Build(f)) return Error::Token;
            Word reached = 1;
            bool change = true;
            while (change)
            {
                change = false;
                for (Index i = 1; i < f.blocks; ++i)
                {
                    if (!(reached & preds[i])) continue;
                    Word d = ~0ull;
                    for (Index j = 0; j < f.blocks; ++j)
                        if (preds[i] & Bit(j)) d &= dom[j];
                    d |= Bit(i);
                    if (dom[i] != d || !(reached & Bit(i))) change = true;
                    dom[i] = d;
                    reached |= Bit(i);
                }
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                if (!(reached & Bit(i))) return Error::Unreachable;
                const auto& b = f.cfg[i];
                if (!memory.Begin(b, i == 0)) return Error::Token;
                for (Index id = b.first + b.params; id < b.end; ++id)
                {
                    const auto& n = f.nodes[id];
                    auto s = GetSpec(n.op);
                    bool addressLoad = n.op == Op::Load && n.type == Type::Ptr && f.info[id].immediate == sizeof(Word);
                    auto result = addressLoad ? Type::Ptr : s.result;
                    if (n.op == Op::Call ? !Scalar(n.type) : result != n.type) return Error::TypeMismatch;
                    for (unsigned k = 0; k < Arity(f, id); ++k)
                    {
                        Type t = Type::I64;
                        if (n.op == Op::Call)
                        {
                            Index source = Operand(f, id, k);
                            if (source >= id) return Error::Dominance;
                            bool argument = k >= f.sites[n.b].tokens;
                            t = argument ? f.nodes[source].type : Type::Memory;
                            if (argument && !Scalar(t)) return Error::TypeMismatch;
                        }
                        // Pointer identity compares the full address. Both
                        // operands must have the same type.
                        if ((n.op == Op::Eq || n.op == Op::Ne) && n.a < id
                            && f.nodes[n.a].type == Type::Ptr) t = Type::Ptr;
                        if (n.op == Op::CallMemory) t = f.nodes[n.a].type;
                        if ((n.op == Op::Gep || n.op == Op::Element) && !k) t = Type::Ptr;
                        if ((n.op == Op::Load || n.op == Op::Store) && k < 2)
                            t = k ? Type::Ptr : Type::Memory;
                        if (n.op == Op::Store && k == 2 && f.info[id].immediate == sizeof(Word)
                            && f.info[id].extra < id && f.nodes[f.info[id].extra].type == Type::Ptr) t = Type::Ptr;
                        if (!Valid(f, Operand(f, id, k), i, id, t)) return Error::Dominance;
                    }
                    if (!memory.Consume(f, id)) return Error::Token;
                }
                if (b.term == Term::Return)
                {
                    if (!memory.Complete(b)) return Error::Token;
                    if (b.value >= b.end || f.nodes[b.value].type != f.result) return Error::TypeMismatch;
                    if (!Valid(f, b.value, i, b.end, f.result)) return Error::Dominance;
                }
                if (b.term == Term::Branch && !Valid(f, b.value, i, b.end, Type::I1)) return Error::TypeMismatch;
                for (unsigned j = 0; j < Successors(b.term); ++j)
                {
                    const auto& e = j ? b.no : b.yes;
                    for (unsigned k = 0; k < e.count; ++k)
                    {
                        auto t = f.nodes[f.cfg[e.target].first + k].type;
                        if (!Valid(f, e.args[k], i, b.end, t)) return Error::TypeMismatch;
                        if (t == Type::Memory && (!memory.Live(e.args[k])
                            || memory.classes[e.args[k]] != memory.classes[f.cfg[e.target].first + k])) return Error::Token;
                    }
                }
            }
            // Secret taint also follows back-edges through block parameters.
            change = true;
            while (change)
            {
                change = false;
                for (Index i = 0; i < f.count; ++i)
                {
                    if (secret[i]) continue;
                    for (unsigned k = 0; k < Arity(f, i); ++k)
                        if (secret[Operand(f, i, k)]) secret[i] = true;
                    if (secret[i]) change = true;
                }
                for (Index i = 0; i < f.blocks; ++i)
                {
                    const auto& b = f.cfg[i];
                    if (b.term == Term::Branch && secret[b.value]) return Error::Secret;
                    for (unsigned j = 0; j < Successors(b.term); ++j)
                    {
                        const auto& e = j ? b.no : b.yes;
                        for (unsigned k = 0; k < e.count; ++k)
                        {
                            Index id = f.cfg[e.target].first + k;
                            if (secret[e.args[k]] && !secret[id])
                            {
                                secret[id] = true;
                                change = true;
                            }
                        }
                    }
                }
            }
            for (Index i = 0; i < f.count; ++i)
                if ((f.nodes[i].op == Op::Call && secret[i])
                    || ((f.nodes[i].op == Op::Load || f.nodes[i].op == Op::Store) && secret[f.nodes[i].b]))
                    return Error::Secret;
            // By this point every call operand is defined and dominates the call.
            for (Index i = 0; i < calls; ++i)
            {
                const auto& site = f.sites[i];
                Type result = f.nodes[definitions[i]].type;
                if (Equal(site.symbol, f.name))
                {
                    if (result != f.result) return Error::TypeMismatch;
                    Index index = 0;
                    for (Index j = 0; j < f.inputs; ++j)
                    {
                        if (f.nodes[j].type == Type::Memory) continue;
                        if (index >= site.count || f.nodes[site.args[index]].type != f.nodes[j].type)
                            return Error::TypeMismatch;
                        ++index;
                    }
                    if (index != site.count) return Error::TypeMismatch;
                }
                for (Index j = 0; j < i; ++j)
                {
                    const auto& previous = f.sites[j];
                    if (!Equal(site.symbol, previous.symbol)) continue;
                    if (site.count != previous.count || f.nodes[definitions[j]].type != result)
                        return Error::TypeMismatch;
                    for (Index k = 0; k < site.count; ++k)
                        if (f.nodes[site.args[k]].type != f.nodes[previous.args[k]].type) return Error::TypeMismatch;
                    break;
                }
            }
            return Error::Ok;
        }
    };
}
