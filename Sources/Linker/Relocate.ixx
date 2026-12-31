/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Slots;

export namespace luna::link
{
    constexpr unsigned win64 = 0x8664;
    constexpr unsigned amd64 = 62;
    constexpr unsigned arm64 = 183;
    constexpr unsigned rv64 = 243;

    auto Relocate(Plan& plan, Index machine) noexcept -> bool
    {
        for (Index i = 0; i < plan.live; ++i)
        {
            const auto& slot = plan.slots[plan.queue[i]];
            for (Index j = slot.first; j < slot.end; ++j)
            {
                auto& fix = plan.fixups[j];
                const auto& symbol = plan.symbols[fix.symbol];
                if (symbol.writable && (machine != amd64 || fix.kind != 2)) return false;
                Index base = symbol.writable ? plan.data[symbol.slot].offset : plan.slots[symbol.slot].offset;
                Word target = base + symbol.value;
                Word pc = slot.offset + fix.at;
                Word delta = target + fix.addend - pc;
                if ((machine == amd64 && (fix.kind == 2 || fix.kind == 4)) || (machine == win64 && fix.kind == 4))
                {
                    if (delta + 2147483648ull > 4294967295ull) return false;
                    fix.instruction = static_cast<Index>(delta);
                }
                else if (machine == arm64 && (fix.kind == 282 || fix.kind == 283))
                {
                    if ((delta & 3) || (pc & 3) || delta + 134217728ull >= 268435456ull) return false;
                    Index op = fix.kind == 282 ? 0x14000000u : 0x94000000u;
                    if ((fix.instruction & 0xfc000000u) != op) return false;
                    fix.instruction = op | static_cast<Index>((delta >> 2) & 0x3ffffff);
                }
                else if (machine == rv64 && (fix.kind == 18 || fix.kind == 19))
                {
                    if ((delta & 1) || (pc & 1) || delta + 2147485696ull > 4294967295ull) return false;
                    if ((fix.instruction & 127) != 23 || (fix.second & 0x707f) != 0x67) return false;
                    if (((fix.instruction >> 7) & 31) != ((fix.second >> 15) & 31)) return false;
                    fix.instruction = (fix.instruction & 4095) | static_cast<Index>((delta + 2048) & 0xfffff000u);
                    fix.second = (fix.second & 0xfffff) | static_cast<Index>((delta & 4095) << 20);
                }
                else return false;
            }
        }
        return true;
    }
}
