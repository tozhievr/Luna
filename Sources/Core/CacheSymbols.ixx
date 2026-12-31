/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.CacheWire;
import Core.Session;
import Core.RecordTypes;
import Codegen.LocalSymbols;

export namespace luna
{
    // A disk symbol is an ordinal in the sorted dependency ranges followed
    // by this module's own declarations. Unrelated files occupy no slots.
    struct CacheSymbols
    {
        using Digest = CacheWire::Digest;
        using Hash = next::vela::crypto::Sha256;
        static constexpr unsigned capacity = skarn::LocalSymbols::capacity;

        struct Range
        {
            Digest name;
            Digest surface;
            unsigned first;
            unsigned count;
        };

        Range modules[Session::moduleLimit];
        unsigned local[capacity];
        unsigned global[capacity];
        unsigned imported = 0;
        unsigned mapped = 0;
        unsigned long long keys[capacity]{};
        unsigned base = 0;

        auto Before(unsigned a, unsigned b) const noexcept -> bool
        {
            for (unsigned i = 0; i < 32; ++i)
            {
                auto x = modules[a].name.bytes[i];
                auto y = modules[b].name.bytes[i];
                if (x != y) return x < y;
            }
            return false;
        }

        auto Bind(unsigned id, const Digest& name, unsigned first,
                  const ModuleSet& dependencies, const ModuleSet& visible,
                  Hash& hash) noexcept -> void
        {
            base = first;
            imported = 0;
            modules[id].name = name;
            modules[id].first = base;
            for (unsigned i = 0; i < capacity; ++i) local[i] = capacity;

            // Canonicalize diamonds independently of which branch ran first.
            unsigned order[Session::moduleLimit];
            unsigned count = 0;
            for (unsigned i = 0; i < id; ++i)
            {
                if (!dependencies.Contains(i)) continue;
                unsigned j = count++;
                while (j && Before(i, order[j - 1]))
                {
                    order[j] = order[j - 1];
                    --j;
                }
                order[j] = i;
            }
            for (unsigned i = 0; i < count; ++i)
            {
                const auto& range = modules[order[i]];
                CacheWire::Byte exposed = visible.Contains(order[i]) ? 1 : 0;
                hash.update(&exposed, 1);
                hash.update(range.surface.bytes, 32);
                for (unsigned j = 0; j < range.count; ++j)
                {
                    if (keys[range.first + j]) continue;
                    local[range.first + j] = imported;
                    global[imported++] = range.first + j;
                }
            }
        }

        auto Encode(unsigned id) const noexcept -> unsigned
        {
            return id < capacity ? local[id] : capacity;
        }

        auto Decode(unsigned id, unsigned total) const noexcept -> unsigned
        {
            if (id >= mapped || global[id] >= total) return capacity;
            return global[id];
        }

        auto Add(unsigned id) noexcept -> void
        {
            local[id] = mapped;
            global[mapped++] = id;
        }

        // A variant belongs to its template, even if its first consumer
        // happened to allocate the physical slot in a different module.
        auto Shared(unsigned id) const noexcept -> bool
        {
            return keys[id] ? (keys[id] >> 32) <= base : id < base;
        }

        auto Order(unsigned id) const noexcept -> unsigned long long
        {
            return keys[id] ? keys[id] : ((id + 1ull) << 32);
        }

        auto Save(CacheWire& w, const RecordTypes::Slots& slots, unsigned total,
                  const bool* demanded) noexcept -> void
        {
            mapped = imported;
            for (unsigned i = base; i < total; ++i)
            {
                keys[i] = slots.keys[i];
                if (!keys[i]) Add(i);
            }
            w.Put(mapped - imported);
            unsigned mark = w.pos;
            w.Put(0);
            unsigned first = mapped;
            for (unsigned i = 0; i < total; ++i)
            {
                if (!keys[i] || !demanded[i]) continue;
                unsigned owner = Encode(static_cast<unsigned>(keys[i] >> 32) - 1);
                if (owner == capacity) continue;
                w.Put(owner);
                w.Put(static_cast<unsigned>(keys[i]));
                Add(i);
            }
            w.Patch(mark, mapped - first);
        }

        // Validate into the cache's scratch directory. The live slot
        // table is only changed by the second, committing decode pass.
        auto Load(CacheWire& w, RecordTypes::Slots& slots, bool apply) noexcept -> unsigned
        {
            unsigned added = w.Get();
            unsigned variants = w.Get();
            if (added > capacity - base || variants > capacity - imported - added) return capacity + 1;
            mapped = imported;
            unsigned total = base + added;
            for (unsigned i = base; i < total; ++i)
            {
                keys[i] = 0;
                Add(i);
            }
            unsigned ordinary = mapped;
            for (unsigned i = 0; i < variants; ++i)
            {
                unsigned owner = w.Get();
                unsigned entry = w.Get();
                if (owner >= ordinary || !(entry >> 16) || (entry & 65535u) >= capacity)
                    return capacity + 1;
                unsigned long long key = ((global[owner] + 1ull) << 32) | entry;
                unsigned id = 0;
                while (id < total && keys[id] != key) ++id;
                if (id == capacity) return capacity + 1;
                if (id == total) keys[total++] = key;
                for (unsigned j = ordinary; j < mapped; ++j)
                    if (global[j] == id) return capacity + 1;
                Add(id);
            }
            if (apply)
                for (unsigned i = base; i < total; ++i) slots.keys[i] = keys[i];
            return total;
        }
    };
}
