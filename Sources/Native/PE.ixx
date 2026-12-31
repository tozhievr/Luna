/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.ELF;

export namespace luna::native
{
    constexpr Word WindowsBase = 0x140000000ull;
    constexpr Id WindowsHeader = 4096;

    auto PeSection(Workspace& w, Id index, const char* name, Id rva, Id virtualSize, Id rawSize, Id flags) noexcept -> void
    {
        Byte* header = w.Image + 0x188 + index * 40;
        Id n = Length(name);
        for (Id i = 0; i < 8; ++i) header[i] = i < n ? static_cast<Byte>(name[i]) : 0;
        Little(header + 8, virtualSize, 4);
        Little(header + 12, rva, 4);
        Little(header + 16, rawSize, 4);
        Little(header + 20, rva, 4);
        Little(header + 36, flags, 4);
    }

    auto PeImage(Workspace& w) noexcept -> Id
    {
        Id text = Align(w.CodeSize, 4096);
        Id ro = text + Align(w.ReadOnlySize, 4096);
        Id rw = ro + Align(w.DataSize, 4096);
        Id image = rw + Align(w.ZeroSize, 4096);
        if (rw > ImageLimit || image < rw) return Limit(w, "Windows image exceeds address range");
        Id base[5]{};
        base[TextSection] = 0;
        base[ConstSection] = text;
        base[DataSection] = rw - DataLimit;
        base[ZeroSection] = rw;
        for (Id i = 0; i < w.ReadOnlySize; ++i) w.Image[text + i] = w.Data[i];
        for (Id i = 0; i < w.DataSize; ++i)
            w.Image[rw - w.DataSize + i] = w.Data[DataLimit - w.DataSize + i];
        for (Id i = 0; i < w.Fixups; ++i)
        {
            const auto& ref = w.References[i];
            const auto& label = w.Labels[ref.Target];
            if (!label.Section || label.Section > ZeroSection) return Fail(w, "unresolved Windows symbol");
            Id target = base[label.Section] + label.Offset;
            if (ref.Section)
            {
                if (ref.Section != DataSection && ref.Section != ConstSection)
                    return Fail(w, "invalid data relocation");
                Id site = base[ref.Section] + ref.Site;
                Word address = WindowsBase + static_cast<Word>(target) + static_cast<int>(ref.Addend);
                Little(w.Image + site, address, 8);
            }
            else Little(w.Image + ref.Site, target + ref.Addend - ref.Site - 4, 4);
        }
        for (Id i = 0; i < WindowsHeader; ++i) w.Image[i] = 0;
        w.Image[0] = 'M';
        w.Image[1] = 'Z';
        Little(w.Image + 0x3c, 0x80, 4);
        Little(w.Image + 0x80, 0x00004550, 4);
        Little(w.Image + 0x84, 0x8664, 2);
        Id sections = 1 + (w.ReadOnlySize ? 1 : 0) + ((w.DataSize || w.ZeroSize) ? 1 : 0);
        Little(w.Image + 0x86, sections, 2);
        Little(w.Image + 0x94, 0xf0, 2);
        Little(w.Image + 0x96, 0x22, 2);
        Little(w.Image + 0x98, 0x20b, 2);
        Little(w.Image + 0x9c, text - WindowsHeader, 4);
        Little(w.Image + 0xa0, (ro - text) + (rw - ro), 4);
        Little(w.Image + 0xa4, w.ZeroSize, 4);
        Little(w.Image + 0xa8, w.Entry, 4);
        Little(w.Image + 0xac, 0x1000, 4);
        Little(w.Image + 0xb0, WindowsBase, 8);
        Little(w.Image + 0xb8, 0x1000, 4);
        Little(w.Image + 0xbc, 0x1000, 4);
        Little(w.Image + 0xc0, 6, 2);
        Little(w.Image + 0xc8, 6, 2);
        Little(w.Image + 0xd0, image, 4);
        Little(w.Image + 0xd4, WindowsHeader, 4);
        Little(w.Image + 0xdc, 3, 2);
        Little(w.Image + 0xde, 0x8160, 2);
        Little(w.Image + 0xe0, 0x100000, 8);
        Little(w.Image + 0xe8, 0x1000, 8);
        Little(w.Image + 0xf0, 0x100000, 8);
        Little(w.Image + 0xf8, 0x1000, 8);
        Little(w.Image + 0x104, 16, 4);
        PeSection(w, 0, ".text", 0x1000, text - WindowsHeader, text - WindowsHeader, 0x60000020);
        Id slot = 1;
        if (w.ReadOnlySize)
            PeSection(w, slot++, ".rdata", text, w.ReadOnlySize, Align(w.ReadOnlySize, 4096), 0x40000040);
        if (w.DataSize || w.ZeroSize)
            PeSection(w, slot, ".data", ro, (rw - ro) + w.ZeroSize, rw - ro, 0xc0000040);
        return rw;
    }

    auto CoffObject(Workspace& w) noexcept -> Id
    {
        return ElfObject(w);
    }
}
