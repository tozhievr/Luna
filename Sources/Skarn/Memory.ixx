/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;

export namespace luna::skarn
{
    // Classes are explicit in TIR. They are not by themselves proof that
    // two addresses are disjoint, so memory operations stay pinned.
    struct MemoryFlow
    {
        Index entry[class_limit];
        Index current[class_limit];
        Index classes[value_limit];
        Index active;
        Index written;

        auto Build(const Function& f) noexcept -> bool
        {
            active = 0;
            written = 0;
            for (Index c = 0; c < class_limit; ++c) entry[c] = none;
            for (Index i = 0; i < f.count; ++i)
            {
                const auto& node = f.nodes[i];
                classes[i] = none;
                if (node.type != Type::Memory) continue;
                if (node.op == Op::Param)
                {
                    if (f.info[i].immediate >= class_limit) return false;
                    Index c = static_cast<Index>(f.info[i].immediate);
                    classes[i] = c;
                    if (i >= f.inputs) continue;
                    if (entry[c] != none) return false;
                    entry[c] = i;
                    active |= 1u << c;
                    continue;
                }
                Index source = node.a;
                if (node.op == Op::CallMemory)
                {
                    if (source >= i || f.nodes[source].op != Op::Call) return false;
                    source = Operand(f, source, i - source - 1);
                }
                else if (node.op != Op::Store) return false;
                if (source >= i || classes[source] == none) return false;
                classes[i] = classes[source];
                written |= 1u << classes[i];
            }
            return (written & ~active) == 0;
        }

        auto Begin(const Block& b, bool first) noexcept -> bool
        {
            for (Index c = 0; c < class_limit; ++c) current[c] = entry[c];
            Index seen = 0;
            for (Index i = b.first; i < b.first + b.params; ++i)
            {
                Index c = classes[i];
                if (c == none) continue;
                if (entry[c] == none || (seen & (1u << c))) return false;
                seen |= 1u << c;
                current[c] = i;
            }
            return first || !(written & ~seen);
        }

        auto Live(Index id) const noexcept -> bool
        {
            return classes[id] != none && current[classes[id]] == id;
        }

        auto Consume(const Function& f, Index id) noexcept -> bool
        {
            const auto& n = f.nodes[id];
            if (n.op == Op::Call)
            {
                Index seen = 0;
                const auto& site = f.sites[n.b];
                for (Index k = 0; k < site.tokens; ++k)
                {
                    Index token = Operand(f, id, k);
                    if (!Live(token)) return false;
                    Index flag = 1u << classes[token];
                    if (seen & flag) return false;
                    seen |= flag;
                }
                // Until a verified callee summary exists, take every class.
                return seen == active;
            }
            if ((n.op == Op::Store || n.op == Op::Load) && !Live(n.a)) return false;
            if (n.op == Op::Store || n.op == Op::CallMemory) current[classes[id]] = id;
            return true;
        }

        auto Complete(const Block& b) const noexcept -> bool
        {
            Index seen = 0;
            if (b.tokens > class_limit) return false;
            for (Index i = 0; i < b.tokens; ++i)
            {
                Index token = b.memory[i];
                if (token >= b.end || !Live(token)) return false;
                Index flag = 1u << classes[token];
                if (seen & flag) return false;
                seen |= flag;
            }
            return seen == active;
        }
    };
}
