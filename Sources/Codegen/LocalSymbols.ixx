/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Codegen.Encoding;
import Core.RecordTypes;

export namespace luna::skarn
{
    struct LocalSymbols
    {
        static constexpr unsigned capacity = RecordTypes::capacity;
        static constexpr unsigned words = (capacity + 63) / 64;

        struct Symbol
        {
            Text name;
            unsigned address;
            unsigned pending;
            unsigned length;
            unsigned destination;
            bool used;
            char label[12];
            Text internal;
            Word reachable[words];
            Word direct[words];
            Word required[words];
        };

        Symbol items[capacity];
        unsigned targets[call_limit];
        unsigned count = 0;
        unsigned current = 0;
        Text problem;
        Text offender;

        auto Reset() noexcept -> void
        {
            count = 0;
            problem = Text{};
            offender = Text{};
        }

        auto Reject(Text reason, Text name) noexcept -> Error
        {
            problem = reason;
            offender = name;
            return Error::Unsupported;
        }

        auto Declare(const RecordTypes& tags) noexcept -> Error
        {
            if (tags.current >= tags.count || tags.count > capacity) return Error::Limit;
            current = tags.slots.physical[tags.current];
            // Names borrow the current source arena. Rebind after the
            // preceding module has been compacted into declarations.
            Reserve(tags.slots.total);
            items[current].name = tags.signatures[tags.current].name;
            return Error::Ok;
        }

        auto Reserve(unsigned total) noexcept -> void
        {
            while (count < total)
            {
                auto& item = items[count];
                item.name = Text{};
                item.address = 0;
                item.pending = 0;
                item.length = 0;
                item.destination = 0;
                item.used = false;
                for (unsigned i = 0; i < words; ++i)
                {
                    item.reachable[i] = 0;
                    item.direct[i] = 0;
                    item.required[i] = 0;
                }
                Writer writer{};
                writer.bytes.bind(item.label);
                writer.Put('F');
                writer.Number(count);
                item.internal = written(writer.bytes, writer.size);
                ++count;
            }
        }

        // A callee is mandatory only if removing every block that calls it
        // disconnects the entry from all returns. Visit loop headers once.
        auto CanReturnWithout(const Function& f, unsigned target) const noexcept -> bool
        {
            Word blocked = 0;
            for (unsigned i = 0; i < f.count; ++i)
            {
                const auto& node = f.nodes[i];
                if (node.op == Op::Call && targets[node.b] == target)
                {
                    blocked |= 1ull << f.info[i].block;
                }
            }
            Word pending = 1;
            while (pending & ~blocked)
            {
                Word frontier = pending & ~blocked;
                blocked |= frontier;
                pending = 0;
                for (unsigned i = 0; i < f.blocks; ++i)
                {
                    if (!(frontier & (1ull << i))) continue;
                    const auto& block = f.cfg[i];
                    if (block.term == Term::Return) return true;
                    pending |= 1ull << block.yes.target;
                    if (block.term == Term::Branch) pending |= 1ull << block.no.target;
                }
            }
            return false;
        }

        // Propagate each new edge to all ancestors without recursive traversal.
        auto Connect(unsigned target) noexcept -> Error
        {
            auto& callee = items[target];
            Word bit = 1ull << (current % 64);
            if (target == current || (callee.reachable[current / 64] & bit))
            {
                return Reject(text("unconditional call cycle at "), callee.name);
            }

            for (unsigned i = 0; i < count; ++i)
            {
                auto& caller = items[i];
                if (i != current && !(caller.reachable[current / 64] & bit)) continue;
                caller.reachable[target / 64] |= 1ull << (target % 64);
                for (unsigned j = 0; j < words; ++j)
                {
                    caller.reachable[j] |= callee.reachable[j];
                }
            }
            return Error::Ok;
        }

        auto Bind(Function& function, bool prototype,
                     const RecordTypes& tags) noexcept -> Error
        {
            auto status = Declare(tags);
            if (status != Error::Ok || prototype) return status;
            if (items[current].address)
            {
                return Reject(text("duplicate definition of "), function.name);
            }
            function.name = items[current].internal;
            for (unsigned i = 0; i < function.calls; ++i)
            {
                auto& site = function.sites[i];
                unsigned logical = tags.targets[i];
                if (logical >= tags.count) return Error::Limit;
                unsigned target = tags.slots.physical[logical];
                if (target >= count || Equal(site.symbol, text("main")))
                {
                    return Reject(text("unsupported call to "), site.symbol);
                }
                const auto& signature = tags.signatures[logical];
                if (site.count != signature.arity + (signature.result ? 1u : 0u)) return Error::TypeMismatch;
                for (unsigned j = 0; j < signature.arity; ++j)
                {
                    if (signature.records[j])
                    {
                        if (function.nodes[site.args[j]].type != Type::Ptr)
                            return Reject(text("expected record address for "), site.symbol);
                        continue;
                    }
                    if (signature.references & (1u << j))
                    {
                        // Reference binding passes the address of the lvalue.
                        const auto& argument = function.nodes[site.args[j]];
                        if (argument.op != Op::Load) return Reject(text("expected lvalue for "), site.symbol);
                        site.args[j] = argument.b;
                        continue;
                    }
                    bool pointer = (signature.pointers & (1u << j)) != 0;
                    if (pointer != (function.nodes[site.args[j]].type == Type::Ptr))
                        return Reject(text("incompatible argument to "), site.symbol);
                }
                items[current].direct[target / 64] |= 1ull << (target % 64);
                items[target].used = true;
                targets[i] = target;
                site.symbol = items[target].internal;
            }
            for (unsigned i = 0; i < function.calls; ++i)
            {
                unsigned target = targets[i];
                if (CanReturnWithout(function, target)) continue;
                items[current].required[target / 64] |= 1ull << (target % 64);
                status = Connect(target);
                if (status != Error::Ok) return status;
            }
            return Error::Ok;
        }
    };
}
