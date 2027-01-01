/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.ELF;

export namespace luna::native
{
    constexpr Word DarwinBase = 0x100000000ull;
    constexpr Id DarwinHeader = 4096;

    auto MachCommand(Workspace& w, Id& cursor, Id cmd, Id size) noexcept -> Byte*
    {
        Byte* out = w.Image + cursor;
        Little(out, cmd, 4);
        Little(out + 4, size, 4);
        cursor += size;
        return out;
    }

    auto MachSegment(Workspace& w, Id& cursor, const char* name, Word vm, Word vmsize,
        Word file, Word filesize, Id maxprot, Id initprot, Id nsects) noexcept -> Byte*
    {
        Byte* out = MachCommand(w, cursor, 0x19, 72 + nsects * 80);
        Id n = Length(name);
        for (Id i = 0; i < 16; ++i) out[8 + i] = i < n ? static_cast<Byte>(name[i]) : 0;
        Little(out + 24, vm, 8);
        Little(out + 32, vmsize, 8);
        Little(out + 40, file, 8);
        Little(out + 48, filesize, 8);
        Little(out + 56, maxprot, 4);
        Little(out + 60, initprot, 4);
        Little(out + 64, nsects, 4);
        return out;
    }

    auto MachDataSection(Byte* out, Word address, Id offset, Id size, bool zero) noexcept -> void
    {
        CopyName(out, zero ? "__bss" : "__data", zero ? 5 : 6);
        CopyName(out + 16, "__DATA", 6);
        Little(out + 32, address, 8);
        Little(out + 40, size, 8);
        Little(out + 48, offset, 4);
        Little(out + 52, 3, 4);
        Little(out + 64, zero ? 1 : 0, 4);
    }

    // LC_DYLD_INFO_ONLY uses segment-relative offsets. Segment 2 is
    // __DATA, after __PAGEZERO and __TEXT. Combine adjacent pointers.
    auto MachRebases(Workspace& w, const Id* base, Id text, Id dataEnd) noexcept -> Id
    {
        Id cursor = dataEnd;
        Id previous = 0;
        for (Id i = 0; i < w.Fixups; ++i)
        {
            const auto& ref = w.References[i];
            if (!ref.Section) continue;
            Id site = base[ref.Section] + ref.Site;
            if (cursor > ImageLimit - 16) return Limit(w, "Mach-O rebase table too large");
            if (!previous) w.Image[cursor++] = 0x11; // SET_TYPE_IMM POINTER
            if (site == previous + 8 && w.Image[cursor - 1] < 0x5f)
                ++w.Image[cursor - 1];
            else
            {
                w.Image[cursor++] = 0x22; // SET_SEGMENT_AND_OFFSET_ULEB
                cursor += Leb(w.Image + cursor, site - text);
                w.Image[cursor++] = 0x51; // DO_REBASE_IMM_TIMES 1
            }
            previous = site;
        }
        if (!previous) return 0;
        Id end = Align(cursor + 1, 8);
        while (cursor < end) w.Image[cursor++] = 0; // DONE
        return end - dataEnd;
    }

    auto MachImage(Workspace& w) noexcept -> Id
    {
        Id text = Align(w.CodeSize, 4096);
        Id ro = text + Align(w.ReadOnlySize, 4096);
        Id rw = ro + Align(w.DataSize, 4096);
        Id image = rw + Align(w.ZeroSize, 4096);
        if (rw > ImageLimit || image < rw) return Limit(w, "macOS image exceeds address range");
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
            if (!label.Section || label.Section > ZeroSection) return Fail(w, "unresolved macOS symbol");
            Id target = base[label.Section] + label.Offset;
            if (ref.Section)
            {
                if (ref.Section != DataSection && ref.Section != ConstSection)
                    return Fail(w, "invalid data relocation");
                Id site = base[ref.Section] + ref.Site;
                if (site < text || site > rw - 8) return Fail(w, "macOS relocation outside data");
                Word address = DarwinBase + static_cast<Word>(target) + static_cast<int>(ref.Addend);
                Little(w.Image + site, address, 8);
            }
            else Little(w.Image + ref.Site, target + ref.Addend - ref.Site - 4, 4);
        }
        Id rebases = MachRebases(w, base, text, rw);
        if (w.Status) return 0;
        Id commands = 0;
        Id cursor = 32;
        MachSegment(w, cursor, "__PAGEZERO", 0, DarwinBase, 0, 0, 0, 0, 0);
        ++commands;
        Byte* textSeg = MachSegment(w, cursor, "__TEXT", DarwinBase, text, 0, text, 7, 5, 1);
        Byte* textSect = textSeg + 72;
        const char* textName = "__text";
        for (Id i = 0; i < 16; ++i) textSect[i] = i < 6 ? static_cast<Byte>(textName[i]) : 0;
        for (Id i = 0; i < 16; ++i) textSect[16 + i] = i < 6 ? static_cast<Byte>("__TEXT"[i]) : 0;
        Little(textSect + 32, DarwinBase + DarwinHeader, 8);
        Little(textSect + 40, w.CodeSize - DarwinHeader, 8);
        Little(textSect + 48, DarwinHeader, 4);
        Little(textSect + 52, 4, 4);
        ++commands;
        if (w.ReadOnlySize || w.DataSize || w.ZeroSize)
        {
            Id count = (rw > text ? 1 : 0) + (w.ZeroSize ? 1 : 0);
            Byte* section = MachSegment(w, cursor, "__DATA", DarwinBase + text,
                image - text, text, rw - text, 3, 3, count) + 72;
            if (rw > text)
            {
                MachDataSection(section, DarwinBase + text, text, rw - text, false);
                section += 80;
            }
            if (w.ZeroSize) MachDataSection(section, DarwinBase + rw, 0, w.ZeroSize, true);
            ++commands;
        }
        Id linkSize = rebases ? Align(rebases, 4096) : 4096;
        MachSegment(w, cursor, "__LINKEDIT", DarwinBase + image, linkSize, rw, rebases, 1, 1, 0);
        ++commands;
        if (rebases)
        {
            Byte* info = MachCommand(w, cursor, 0x80000022, 48);
            Little(info + 8, rw, 4);
            Little(info + 12, rebases, 4);
            ++commands;
        }
        Byte* linker = MachCommand(w, cursor, 0xe, 32);
        Little(linker + 8, 12, 4);
        const char* dyld = "/usr/lib/dyld";
        for (Id i = 0; i < 13; ++i) linker[12 + i] = static_cast<Byte>(dyld[i]);
        ++commands;
        Byte* uuid = MachCommand(w, cursor, 0x1b, 24);
        uuid[8] = 0x4c; uuid[9] = 0x75; uuid[10] = 0x6e; uuid[11] = 0x61;
        ++commands;
        Byte* build = MachCommand(w, cursor, 0x32, 24);
        Little(build + 8, 1, 4);
        Little(build + 12, 0x000a0c00, 4);
        Little(build + 16, 0x000a0c00, 4);
        ++commands;
        Byte* entry = MachCommand(w, cursor, 0x80000028, 24);
        Little(entry + 8, w.Entry, 8);
        ++commands;
        Byte* dylib = MachCommand(w, cursor, 0xc, 56);
        Little(dylib + 8, 24, 4);
        Little(dylib + 16, 0x00010000, 4);
        Little(dylib + 20, 0x00010000, 4);
        const char* lib = "/usr/lib/libSystem.B.dylib";
        for (Id i = 0; i < 27; ++i) dylib[24 + i] = static_cast<Byte>(lib[i]);
        ++commands;
        Byte* sym = MachCommand(w, cursor, 2, 24);
        Little(sym + 8, rw + rebases, 4);
        Little(sym + 16, rw + rebases, 4);
        ++commands;
        MachCommand(w, cursor, 0xb, 80);
        ++commands;
        if (cursor > DarwinHeader) return Limit(w, "Mach-O header exceeds page");
        for (Id i = cursor; i < DarwinHeader; ++i) w.Image[i] = 0;
        Little(w.Image, 0xfeedfacf, 4);
        Little(w.Image + 4, 0x01000007, 4);
        Little(w.Image + 8, 3, 4);
        Little(w.Image + 12, 2, 4);
        Little(w.Image + 16, commands, 4);
        Little(w.Image + 20, cursor - 32, 4);
        Little(w.Image + 24, 0x00200085, 4);
        return rw + rebases;
    }
}
