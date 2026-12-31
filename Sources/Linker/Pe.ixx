/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Image;
export import Linker.Coff;

export namespace luna::link
{
    struct Pe
    {
        Index ids[slot_limit];
        char tail[slot_limit * 268 + 12288];
        unsigned size = 0;

        auto GetWord(Index value) noexcept -> void
        {
            for (unsigned i = 0; i < 4; ++i)
                tail[size++] = static_cast<char>((value >> (8 * i)) & 255);
        }

        auto Section(Image& h, Word name, Index at, Index bytes, Index flags) noexcept -> void
        {
            h.Put(name, 8); h.Put(bytes); h.Put(at);
            h.Put((bytes + 511) / 512 * 512); h.Put(at); h.Put(0, 8); h.Put(0); h.Put(flags);
        }

        auto Build(const Plan& plan, const Coff& coff, Image& h) noexcept -> void
        {
            // PE requires a sorted exception directory even after slots move.
            Index count = 0;
            for (Index i = 0; i < plan.live; ++i)
            {
                Index id = plan.queue[i];
                if (!coff.unwind[id].size) continue;
                Index j = count++;
                while (j && plan.slots[ids[j - 1]].offset > plan.slots[id].offset)
                {
                    ids[j] = ids[j - 1];
                    --j;
                }
                ids[j] = id;
            }
            Index data = (plan.length + 4095) / 4096 * 4096;
            size = 0;
            while (plan.length + size < data) GetWord(0);
            Index xdata = data + (12 * count + 4095) / 4096 * 4096;
            Index at = xdata;
            for (Index i = 0; i < count; ++i)
            {
                const auto& s = plan.slots[ids[i]];
                GetWord(s.offset); GetWord(s.offset + s.size); GetWord(at);
                at += coff.unwind[ids[i]].size;
            }
            while (plan.length + size < xdata) GetWord(0);
            for (Index i = 0; i < count; ++i)
            {
                const auto& record = coff.unwind[ids[i]];
                for (Index j = 0; j < record.size; ++j) tail[size++] = record.data[j];
            }
            while ((plan.length + size) % 512) GetWord(0);
            Index bytes = plan.length + size - data;
            h.size = 0;
            h.Put(0x5a4d);
            while (h.size < 60) h.Put(0);
            h.Put(64); h.Put(0x4550);
            h.Put(win64, 2); h.Put(count ? 3 : 1, 2);
            h.Put(0); h.Put(0); h.Put(0); h.Put(240, 2); h.Put(0x23, 2);
            h.Put(0x20b); h.Put(data - first_slot); h.Put(bytes); h.Put(0);
            h.Put(plan.entry); h.Put(first_slot); h.Put(0x140000000ull, 8);
            h.Put(4096); h.Put(512); h.Put(6); h.Put(0); h.Put(6); h.Put(0);
            h.Put((data + bytes + 4095) / 4096 * 4096); h.Put(512); h.Put(0);
            h.Put(3, 2); h.Put(0x8100, 2);
            h.Put(1048576, 8); h.Put(4096, 8); h.Put(1048576, 8); h.Put(4096, 8);
            h.Put(0); h.Put(16);
            for (Index i = 0; i < 16; ++i)
            {
                h.Put(i == 3 && count ? data : 0);
                h.Put(i == 3 ? count * 12 : 0);
            }
            Section(h, 0x747865742eull, first_slot, data - first_slot, 0x60000020);
            if (count)
            {
                Section(h, 0x61746164702eull, data, count * 12, 0x40000040);
                Section(h, 0x61746164782eull, xdata, at - xdata, 0x40000040);
            }
        }
    };
}
