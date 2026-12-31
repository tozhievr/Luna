/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Relocate;
export import Linker.Pages;

export namespace luna::link
{
    struct Object
    {
        Pages bytes;
        Index tables;
        Index sections;
        Index machine;

        auto Header(Index id) noexcept -> Index
        {
            return tables + 64 * id;
        }

        auto String(Index table, Word pos) noexcept -> Text
        {
            Word size = bytes.Get(table + 32, 8);
            if (pos >= size) return Text{};
            Index start = static_cast<Index>(bytes.Get(table + 24, 8) + pos);
            Index len = 0;
            while (len < 1025 && pos + len < size)
            {
                auto c = bytes.At(start + len);
                if (!c) break;
                bytes.name[len++] = static_cast<char>(c);
            }
            if (pos + len == size || len > 1024) return Text{};
            return written(buffer(bytes.name), len);
        }

        auto Scan(Plan& plan) noexcept -> bool
        {
            if (plan.count >= slot_limit || !bytes.Fits(0, 64) || bytes.Get(0) != 0x464c457f || bytes.Get(4, 3) != 0x010102
                || bytes.Get(16, 2) != 1 || bytes.Get(18, 2) != machine || bytes.Get(20) != 1 || bytes.Get(58, 2) != 64) return false;
            if (bytes.Get(48) != 0) return false;
            sections = static_cast<Index>(bytes.Get(60, 2));
            if (!sections || !bytes.Fits(bytes.Get(40, 8), sections * 64)) return false;
            tables = static_cast<Index>(bytes.Get(40, 8));
            Index code = 0;
            Index writable = 0;
            auto& data = plan.data[plan.count];
            data.size = 0;
            Index sym = 0;
            Index rela = 0;
            for (Index i = 1; i < sections; ++i)
            {
                auto h = Header(i);
                auto kind = bytes.Get(h + 4);
                Word size = bytes.Get(h + 32, 8);
                if (kind != 8 && !bytes.Fits(bytes.Get(h + 24, 8), size)) return false;
                if (kind == 2)
                {
                    if (sym || size % 24 || bytes.Get(h + 56, 8) != 24) return false;
                    sym = i;
                }
                auto flags = bytes.Get(h + 8, 8);
                if (size && (flags & 2) && (flags & 1))
                {
                    if (machine != amd64 || writable || flags != 3 || (kind != 1 && kind != 8)
                        || bytes.Get(h + 48, 8) > 64 || size > image_limit) return false;
                    writable = i;
                    data.size = static_cast<Index>(size);
                    data.source = kind == 8 ? missing : static_cast<Index>(bytes.Get(h + 24, 8));
                    data.first = 0;
                    data.end = 0;
                }
                if (size && (flags & 4))
                {
                    if (code || kind != 1 || flags != 6 || bytes.Get(h + 48, 8) > 64) return false;
                    code = i;
                }
            }
            if (!sym || !code) return false;
            for (Index i = 1; i < sections; ++i)
            {
                auto h = Header(i);
                if (writable && bytes.Get(h + 44) == writable
                    && (bytes.Get(h + 4) == 4 || bytes.Get(h + 4) == 9)) return false;
                if (bytes.Get(h + 44) != code) continue;
                if (bytes.Get(h + 4) == 9) return false;
                if (bytes.Get(h + 4) != 4) continue;
                if (rela || bytes.Get(h + 40) != sym || bytes.Get(h + 32, 8) % 24 || bytes.Get(h + 56, 8) != 24) return false;
                rela = i;
            }
            Index table = Header(sym);
            if (bytes.Get(table + 40) >= sections) return false;
            Index str = Header(static_cast<Index>(bytes.Get(table + 40)));
            if (bytes.Get(str + 4) != 3) return false;
            Index begin = static_cast<Index>(bytes.Get(table + 24, 8));
            Index entries = static_cast<Index>(bytes.Get(table + 32, 8) / 24);
            auto& slot = plan.slots[plan.count];
            slot.source = static_cast<Index>(bytes.Get(Header(code) + 24, 8));
            slot.size = static_cast<Index>(bytes.Get(Header(code) + 32, 8));
            if (slot.size > image_limit) return false;
            slot.first = plan.edges;
            slot.live = false;
            for (Index i = 1; i < entries; ++i)
            {
                Index s = begin + i * 24;
                Word section = bytes.Get(s + 6, 2);
                bool variable = writable && section == writable;
                if ((!variable && section != code) || bytes.Get(s + 4, 1) < 16) continue;
                if (bytes.Get(s + 4, 1) >= 32 || bytes.Get(s + 8, 8) >= (variable ? data.size : slot.size)) return false;
                Index key = plan.Intern(String(str, bytes.Get(s)));
                if (!plan.Define(key, static_cast<Index>(bytes.Get(s + 8, 8)), variable)) return false;
            }
            if (rela)
            {
                Index h = Header(rela);
                Index r = static_cast<Index>(bytes.Get(h + 24, 8));
                Index end = r + static_cast<Index>(bytes.Get(h + 32, 8));
                for (; r < end; r += 24)
                {
                    if (plan.edges == fixup_limit || bytes.Get(r + 12) >= entries) return false;
                    Index s = begin + 24 * static_cast<Index>(bytes.Get(r + 12));
                    if ((bytes.Get(s + 4, 1) >> 4) != 1 || (bytes.Get(s + 6, 2) && bytes.Get(s + 6, 2) != code
                        && bytes.Get(s + 6, 2) != writable)) return false;
                    auto& fix = plan.fixups[plan.edges++];
                    fix.symbol = plan.Intern(String(str, bytes.Get(s)));
                    fix.kind = static_cast<Index>(bytes.Get(r + 8));
                    fix.addend = bytes.Get(r + 16, 8);
                    fix.width = machine == rv64 ? 8u : 4u;
                    if (fix.symbol == missing || slot.size < fix.width || bytes.Get(r, 8) > slot.size - fix.width) return false;
                    fix.at = static_cast<Index>(bytes.Get(r, 8));
                    fix.instruction = static_cast<Index>(bytes.Get(slot.source + fix.at));
                    if (fix.width == 8) fix.second = static_cast<Index>(bytes.Get(slot.source + fix.at + 4));
                }
            }
            slot.end = plan.edges;
            ++plan.count;
            return true;
        }
    };
}
