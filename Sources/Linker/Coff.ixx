/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Pages;
export import Linker.Relocate;

export namespace luna::link
{
    struct Unwind
    {
        Index size;
        char data[256];
    };

    struct Coff
    {
        Unwind unwind[slot_limit];
        Index table;
        Index count;
        Index strings;
        Index length;

        auto GetSymbol(Pages& b, Plan& plan, Index pos) noexcept -> Index
        {
            Index limit = 8;
            if (!b.Get(pos))
            {
                auto index = b.Get(pos + 4);
                if (index < 4 || index >= length) return missing;
                pos = strings + static_cast<Index>(index);
                limit = length - static_cast<Index>(index);
            }
            Index n = 0;
            while (n < limit && n < 1025)
            {
                auto c = b.At(pos + n);
                if (!c) break;
                b.name[n++] = static_cast<char>(c);
            }
            if (n > 1024 || (n == limit && pos >= strings)) return missing;
            return plan.Intern(written(buffer(b.name), n));
        }

        auto Scan(Pages& b, Plan& plan) noexcept -> bool
        {
            if (plan.count >= slot_limit || !b.Fits(0, 20) || b.Get(0, 2) != win64 || b.Get(16, 2)) return false;
            Index sections = static_cast<Index>(b.Get(2, 2));
            if (!b.Fits(20, 40 * sections)) return false;
            table = static_cast<Index>(b.Get(8));
            count = static_cast<Index>(b.Get(12));
            if (!b.Fits(table, count * 18ull + 4)) return false;
            strings = table + count * 18;
            length = static_cast<Index>(b.Get(strings));
            if (length < 4 || !b.Fits(strings, length)) return false;
            Index code = 0;
            Index xdata = 0;
            Index pdata = 0;
            for (Index i = 1; i <= sections; ++i)
            {
                Index h = 20 + (i - 1) * 40;
                if (!b.Get(h + 16)) continue;
                if (!b.Fits(b.Get(h + 20), b.Get(h + 16)) || !b.Fits(b.Get(h + 24), b.Get(h + 32, 2) * 10)) return false;
                Word name = b.Get(h, 8);
                if (name == 0x747865742eull && !code) code = i;
                else if (name == 0x61746164782eull && !xdata) xdata = i;
                else if (name == 0x61746164702eull && !pdata) pdata = i;
                else return false;
            }
            if (!code || (!xdata != !pdata)) return false;
            Index h = 20 + (code - 1) * 40;
            if (!(b.Get(h + 36) & 0x20000000) || ((b.Get(h + 36) >> 20) & 15) > 7) return false;
            auto& slot = plan.slots[plan.count];
            slot.source = static_cast<Index>(b.Get(h + 20));
            slot.size = static_cast<Index>(b.Get(h + 16));
            if (slot.size > image_limit) return false;
            slot.live = false;
            slot.first = plan.edges;
            for (Index i = 0; i < count; ++i)
            {
                Index pos = table + 18 * i;
                Index aux = static_cast<Index>(b.Get(pos + 17, 1));
                if (aux >= count - i) return false;
                i += aux;
                if (b.Get(pos + 16, 1) != 2 || b.Get(pos + 12, 2) != code) continue;
                Index key = GetSymbol(b, plan, pos);
                if (b.Get(pos + 8) >= slot.size || !plan.Define(key, static_cast<Index>(b.Get(pos + 8)))) return false;
            }
            Index start = static_cast<Index>(b.Get(h + 24));
            for (Index i = 0; i < b.Get(h + 32, 2); ++i)
            {
                Index r = start + i * 10;
                if (plan.edges == fixup_limit || b.Get(r + 4) >= count || b.Get(r + 8, 2) != 4
                    || b.Get(r) + 4 > slot.size) return false;
                Index pos = table + 18 * static_cast<Index>(b.Get(r + 4));
                if (b.Get(pos + 16, 1) != 2) return false;
                auto& fix = plan.fixups[plan.edges++];
                fix.symbol = GetSymbol(b, plan, pos);
                if (fix.symbol == missing) return false;
                fix.at = static_cast<Index>(b.Get(r));
                fix.kind = 4;
                fix.width = 4;
                Word value = b.Get(slot.source + fix.at);
                if (value & 0x80000000u) value |= 0xffffffff00000000ull;
                fix.addend = value - 4;
            }
            slot.end = plan.edges;
            auto& record = unwind[plan.count];
            record.size = 0;
            if (xdata)
            {
                // A single RUNTIME_FUNCTION spanning this object's .text.
                Index x = 20 + (xdata - 1) * 40;
                Index p = 20 + (pdata - 1) * 40;
                Index at = static_cast<Index>(b.Get(p + 20));
                if (b.Get(p + 16) != 12 || b.Get(p + 32, 2) != 3 || b.Get(x + 32, 2)
                    || b.Get(at) || b.Get(at + 4) != slot.size || b.Get(at + 8)) return false;
                for (Index i = 0; i < 3; ++i)
                {
                    Index r = static_cast<Index>(b.Get(p + 24)) + 10 * i;
                    if (b.Get(r) != 4 * i || b.Get(r + 8, 2) != 3 || b.Get(r + 4) >= count) return false;
                    Index s = table + 18 * static_cast<Index>(b.Get(r + 4));
                    if (b.Get(s + 8) || b.Get(s + 12, 2) != (i == 2 ? xdata : code)) return false;
                }
                record.size = static_cast<Index>(b.Get(x + 16));
                Index src = static_cast<Index>(b.Get(x + 20));
                if (record.size < 4 || record.size > 256 || record.size % 4 || b.At(src) != 1
                    || 4 + 2 * b.At(src + 2) > record.size) return false;
                for (Index i = 0; i < record.size; ++i) record.data[i] = static_cast<char>(b.At(src + i));
            }
            ++plan.count;
            return true;
        }
    };
}
