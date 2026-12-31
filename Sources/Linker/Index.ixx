/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Coff;

export namespace luna::link
{
    // Object-local metadata only. References are names, never process-local
    // symbol indices. Record before layout and before applying relocations.
    struct ObjectIndex
    {
        char data[262144];
        Index pos;
        Index limit;
        bool failed;

        auto Put(Word value, unsigned n = 4) noexcept -> void
        {
            if (failed || n > sizeof(data) - pos)
            {
                failed = true;
                return;
            }
            for (unsigned i = 0; i < n; ++i)
            {
                data[pos++] = static_cast<char>(value & 255);
                value >>= 8;
            }
        }

        auto Get(unsigned n = 4) noexcept -> Word
        {
            if (failed || n > limit - pos)
            {
                failed = true;
                return 0;
            }
            Word v = 0;
            for (unsigned i = 0; i < n; ++i)
                v |= static_cast<Word>(static_cast<unsigned char>(data[pos++])) << (8 * i);
            return v;
        }

        auto Integer() noexcept -> Index
        {
            return static_cast<Index>(Get());
        }

        auto Name(Text s) noexcept -> void
        {
            Put(s.size());
            for (Index i = 0; i < s.size() && !failed; ++i) Put(static_cast<unsigned char>(s[i]), 1);
        }

        auto GetSymbol(Plan& plan) noexcept -> Index
        {
            Index n = Integer();
            if (failed || n > limit - pos) return missing;
            Index start = pos;
            pos += n;
            return plan.Intern(written(buffer(data), limit).sub(start, n));
        }

        auto Save(const Plan& plan, const Unwind& unwind, Index begin) noexcept -> Index
        {
            pos = 0;
            failed = false;
            const auto& slot = plan.slots[plan.count - 1];
            Put(slot.source); Put(slot.size);
            const auto& writable = plan.data[plan.count - 1];
            Put(writable.size);
            if (writable.size) Put(writable.source);
            Put(unwind.size);
            for (Index i = 0; i < unwind.size; ++i) Put(static_cast<unsigned char>(unwind.data[i]), 1);
            Put(plan.defined - begin);
            for (Index i = begin; i < plan.defined && !failed; ++i)
            {
                const auto& s = plan.symbols[plan.definitions[i]];
                Name(s.name);
                Put(s.value); Put(s.writable ? 1u : 0u, 1);
            }
            Put(slot.end - slot.first);
            for (Index i = slot.first; i < slot.end && !failed; ++i)
            {
                const auto& f = plan.fixups[i];
                Name(plan.symbols[f.symbol].name);
                Put(f.at); Put(f.kind); Put(f.addend, 8); Put(f.instruction);
                if (f.width == 8) Put(f.second);
            }
            return failed ? 0u : pos;
        }

        auto Load(Plan& plan, Unwind& unwind, Index machine, Index size, Index file_size) noexcept -> bool
        {
            if (size > sizeof(data) || plan.count >= slot_limit) return false;
            pos = 0;
            failed = false;
            limit = size;
            auto& slot = plan.slots[plan.count];
            slot.source = Integer();
            slot.size = Integer();
            if (!slot.size || slot.size > image_limit || slot.source > file_size
                || slot.size > file_size - slot.source) return false;
            auto& writable = plan.data[plan.count];
            writable.size = Integer();
            if (writable.size)
            {
                if (machine != amd64 || writable.size > image_limit) return false;
                writable.source = Integer();
                if (writable.source != missing && (writable.source > file_size
                    || writable.size > file_size - writable.source)) return false;
                writable.first = 0;
                writable.end = 0;
            }
            unwind.size = Integer();
            if (unwind.size && (machine != win64 || unwind.size > sizeof(unwind.data)
                || unwind.size < 4 || unwind.size % 4)) return false;
            for (Index i = 0; i < unwind.size; ++i) unwind.data[i] = static_cast<char>(Get(1));
            if (unwind.size && (unwind.data[0] != 1
                || 4 + 2 * static_cast<unsigned char>(unwind.data[2]) > unwind.size)) return false;
            Index symbols = Integer();
            if (symbols > symbol_limit - plan.defined) return false;
            for (Index i = 0; i < symbols; ++i)
            {
                Index key = GetSymbol(plan);
                Index value = Integer();
                Word section = Get(1);
                if (section > 1 || value >= (section ? writable.size : slot.size)
                    || !plan.Define(key, value, section != 0)) return false;
            }
            Index edges = Integer();
            if (edges > fixup_limit - plan.edges) return false;
            slot.first = plan.edges;
            slot.live = false;
            for (Index i = 0; i < edges; ++i)
            {
                auto& fix = plan.fixups[plan.edges++];
                fix.symbol = GetSymbol(plan);
                fix.at = Integer();
                fix.kind = Integer();
                fix.addend = Get(8);
                fix.instruction = Integer();
                fix.width = machine == rv64 ? 8u : 4u;
                if (fix.width == 8) fix.second = Integer();
                if (fix.symbol == missing || fix.width > slot.size || fix.at > slot.size - fix.width) return false;
            }
            slot.end = plan.edges;
            ++plan.count;
            return !failed && pos == limit;
        }
    };
}
