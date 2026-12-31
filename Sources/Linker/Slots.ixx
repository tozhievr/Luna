/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.slice;

export namespace luna::link
{
    using Word = std::uint64_t;
    using Index = unsigned;
    constexpr Index missing = 0xffffffffu;
    constexpr Index slot_limit = 4096;
    constexpr Index fixup_limit = 65536;
    constexpr Index symbol_limit = 16384;
    constexpr Index image_limit = 128 * 1024 * 1024;
    constexpr Index first_slot = 4096;

    struct Slot
    {
        Index source;
        Index size;
        Index offset;
        Index capacity;
        Index first;
        Index end;
        bool live;
    };

    struct Symbol
    {
        Text name;
        Index slot;
        Index value;
        bool writable;
    };

    struct Fixup
    {
        Index at;
        Index symbol;
        Index kind;
        Word addend;
        Index instruction;
        Index second;
        unsigned width;
    };

    struct Plan
    {
        Slot slots[slot_limit];
        Slot data[slot_limit];
        Index text_end;
        Index data_start;
        Symbol symbols[symbol_limit];
        Fixup fixups[fixup_limit];
        char names[1048576];
        Index definitions[symbol_limit];
        Index defined = 0;
        Index queue[slot_limit];
        Index reserved[slot_limit];
        Index gap[slot_limit];
        Index room[slot_limit];
        Index used = 0;
        Index count = 0;
        Index edges = 0;
        Index length = first_slot;
        Index entry = 0;
        Index live = 0;

        auto Intern(Text name) noexcept -> Index
        {
            if (name.empty() || name.size() > 1024) return missing;
            Index hash = 5381;
            for (Index i = 0; i < name.size(); ++i) hash = hash * 33 + static_cast<unsigned char>(name[i]);
            for (Index i = 0; i < symbol_limit; ++i)
            {
                Index key = (hash + i) % symbol_limit;
                auto& s = symbols[key];
                if (s.name.empty())
                {
                    if (name.size() > sizeof(names) - used) return missing;
                    Index pos = used;
                    for (Index j = 0; j < name.size(); ++j) names[used++] = name[j];
                    s.name = written(buffer(names), used).sub(pos, name.size());
                    s.slot = missing;
                    return key;
                }
                if (s.name.size() != name.size()) continue;
                Index j = 0;
                while (j < name.size() && s.name[j] == name[j]) ++j;
                if (j == name.size()) return key;
            }
            return missing;
        }

        auto Define(Index key, Index value, bool writable = false) noexcept -> bool
        {
            if (key == missing || symbols[key].slot != missing || defined >= symbol_limit) return false;
            definitions[defined++] = key;
            symbols[key].slot = count;
            symbols[key].value = value;
            symbols[key].writable = writable;
            return true;
        }

        auto Mark(Index key) noexcept -> bool
        {
            Index id = symbols[key].slot;
            if (id >= count) return false;
            if (!slots[id].live)
            {
                queue[live++] = id;
                slots[id].live = true;
            }
            return true;
        }

        auto GetLayout(Text start) noexcept -> bool
        {
            Index root = Intern(start);
            if (root == missing || !Mark(root) || symbols[root].writable) return false;
            for (Index i = 0; i < live; ++i)
            {
                const auto& s = slots[queue[i]];
                for (Index j = s.first; j < s.end; ++j)
                    if (!Mark(fixups[j].symbol)) return false;
            }
            // Keep stable addresses, then reuse the smallest suitable hole.
            // Only the old reservations need sorting. New placements consume
            // a prefix of a gap or extend the image.
            length = first_slot;
            Index occupied = 0;
            for (Index i = 0; i < live; ++i)
            {
                Index id = queue[i];
                auto& s = slots[id];
                if (s.capacity < s.size)
                {
                    s.capacity = 0;
                    continue;
                }
                if (s.offset < first_slot || s.offset > image_limit || s.capacity > image_limit - s.offset
                    || s.offset % 64 || s.capacity % 64) return false;
                Index j = occupied++;
                while (j && slots[reserved[j - 1]].offset > s.offset)
                {
                    reserved[j] = reserved[j - 1];
                    --j;
                }
                reserved[j] = id;
            }
            Index gaps = 0;
            for (Index i = 0; i < occupied; ++i)
            {
                const auto& s = slots[reserved[i]];
                if (s.offset < length) return false;
                if (s.offset > length)
                {
                    gap[gaps] = length;
                    room[gaps++] = s.offset - length;
                }
                length = s.offset + s.capacity;
            }
            for (Index i = 0; i < live; ++i)
            {
                auto& s = slots[queue[i]];
                if (s.capacity) continue;
                Index best = missing;
                for (Index j = 0; j < gaps; ++j)
                    if (room[j] >= s.size && (best == missing || room[j] < room[best])) best = j;
                s.capacity = (s.size + s.size / 8 + 63) / 64 * 64;
                if (best != missing)
                {
                    if (s.capacity > room[best]) s.capacity = room[best];
                    s.offset = gap[best];
                    gap[best] += s.capacity;
                    room[best] -= s.capacity;
                    continue;
                }
                if (s.capacity > image_limit - length) s.capacity = (s.size + 63) / 64 * 64;
                if (s.capacity > image_limit - length) return false;
                s.offset = length;
                length += s.capacity;
            }
            text_end = length;
            data_start = 0;
            for (Index i = 0; i < live; ++i)
            {
                auto& d = data[queue[i]];
                if (!d.size) continue;
                if (!data_start)
                {
                    data_start = (length + 4095) / 4096 * 4096;
                    length = data_start;
                }
                d.offset = length;
                d.capacity = (d.size + 63) / 64 * 64;
                if (d.capacity > image_limit - length) return false;
                length += d.capacity;
            }
            entry = slots[symbols[root].slot].offset + symbols[root].value;
            return true;
        }
    };
}
