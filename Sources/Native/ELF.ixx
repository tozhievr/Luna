/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Unwind;

export namespace luna::native
{
    auto ElfSection(Workspace& w, Sections& plan, Id headers, Id names, Id index,
        const char* name, Id kind, Id flags, Id offset, Id bytes, Id alignment,
        Id link = 0, Id info = 0, Id entry = 0) noexcept -> void
    {
        Id length = Length(name);
        Id label = Reserve(w, plan, length + 1, 1);
        if (w.Status) return;
        CopyName(w.Image + label, name, length);
        Byte* header = w.Image + headers + 64 * index;
        Little(header, label - names, 4);
        Little(header + 4, kind, 4);
        Little(header + 8, flags, 8);
        Little(header + 24, offset, 8);
        Little(header + 32, bytes, 8);
        Little(header + 40, link, 4);
        Little(header + 44, info, 4);
        Little(header + 48, alignment, 8);
        Little(header + 56, entry, 8);
    }

    auto ElfSymbol(Workspace& w, Sections& plan, Id number, Id name,
        Id flags, Id section, Id offset, Id size) noexcept -> void
    {
        Byte* symbol = w.Image + plan.Symbols + 24 * number;
        if (name && name < TokenLimit) Little(symbol, SymbolName(w, plan, name), 4);
        symbol[4] = static_cast<Byte>(flags);
        Little(symbol + 6, section, 2);
        Little(symbol + 8, SectionOffset(w, section, offset), 8);
        Little(symbol + 16, size, 8);
    }

    auto ElfObject(Workspace& w) noexcept -> Id
    {
        Sections plan{};
        PrepareSections(w, plan, false);
        Id local = 5;
        for (Id i = 0; i < w.Compiled; ++i)
        {
            const auto& fn = w.Routines[w.Queue[i]];
            if (!w.Labels[fn.Label].Name) ++local;
        }
        Id count = local + plan.Globals;
        plan.Symbols = Reserve(w, plan, 24 * count, 8);
        plan.Strings = Reserve(w, plan, 1, 1);
        if (w.Status) return 0;
        for (Id i = 1; i <= 4; ++i)
        {
            Byte* section = w.Image + plan.Symbols + 24 * i;
            section[4] = 3;
            Little(section + 6, i, 2);
        }

        // Keep local function names and extents for symbolizing a kernel
        // fault in the link map. They do not participate in external lookup.
        Id number = 5;
        for (Id i = 0; i < w.Compiled && !w.Status; ++i)
        {
            const auto& fn = w.Routines[w.Queue[i]];
            const auto& label = w.Labels[fn.Label];
            if (label.Name) continue;
            Id end = fn.CodeEnd;
            ElfSymbol(w, plan, number++, w.Names[fn.SymbolId].Name, 2,
                TextSection, label.Offset, end - label.Offset);
        }
        for (Id i = 1; i <= w.LabelCount && !w.Status; ++i)
        {
            auto& label = w.Labels[i];
            if (!label.Name || w.LinkNames[label.Name] != i) continue;
            label.Symbol = number++;
            if (label.CommonAlignment)
                ElfSymbol(w, plan, label.Symbol, label.Name, 17, 0xfff2, label.CommonAlignment, label.Offset);
            else
                ElfSymbol(w, plan, label.Symbol, label.Name, label.Section == TextSection ? 18 : 16,
                    label.Section, label.Offset, 0);
        }
        WriteRelocations(w, plan, false);
        plan.StringSize = plan.End - plan.Strings;
        Id array = Reserve(w, plan, HasStartup(w) ? 8 : 0, 8);
        Id relocation = Reserve(w, plan, HasStartup(w) ? 24 : 0, 8);
        Id fini = Reserve(w, plan, w.FiniLabel ? 8 : 0, 8);
        Id finiRelocation = Reserve(w, plan, w.FiniLabel ? 24 : 0, 8);
        UnwindSections unwind{};
        WriteFrames(w, plan, unwind);
        Id finiIndex = HasStartup(w) ? 13 : 11;
        Id frames = finiIndex + (w.FiniLabel ? 2 : 0);
        Id sections = frames + (w.Personality ? 2 : 0);
        Id abi = WriteAbiInfo(w, plan, false);
        if (abi) ++sections;
        Id headers = Reserve(w, plan, sections * 64, 8);
        Id names = Reserve(w, plan, 1, 1);
        if (w.Status) return 0;
        ElfSection(w, plan, headers, names, 1, ".text", 1, 6, plan.Starts[1], plan.Sizes[1], 16);
        ElfSection(w, plan, headers, names, 2, ".rodata", 1, 2, plan.Starts[2], plan.Sizes[2], 4096);
        ElfSection(w, plan, headers, names, 3, ".data", 1, 3, plan.Starts[3], plan.Sizes[3], 4096);
        ElfSection(w, plan, headers, names, 4, ".bss", 8, 3, 0, plan.Sizes[4], 4096);
        ElfSection(w, plan, headers, names, 5, ".rela.text", 4, 0,
            plan.Relocations[1], 24 * plan.Counts[1], 8, 8, 1, 24);
        ElfSection(w, plan, headers, names, 6, ".rela.rodata", 4, 0,
            plan.Relocations[2], 24 * plan.Counts[2], 8, 8, 2, 24);
        ElfSection(w, plan, headers, names, 7, ".rela.data", 4, 0,
            plan.Relocations[3], 24 * plan.Counts[3], 8, 8, 3, 24);
        ElfSection(w, plan, headers, names, 8, ".symtab", 2, 0,
            plan.Symbols, count * 24, 8, 9, local, 24);
        ElfSection(w, plan, headers, names, 9, ".strtab", 3, 0, plan.Strings, plan.StringSize, 1);
        ElfSection(w, plan, headers, names, 10, ".shstrtab", 3, 0, names, 0, 1);
        if (HasStartup(w))
        {
            ElfSection(w, plan, headers, names, 11, ".init_array", 14, 3, array, 8, 8, 0, 0, 8);
            ElfSection(w, plan, headers, names, 12, ".rela.init_array", 4, 0,
                relocation, 24, 8, 8, 11, 24);
        }
        if (w.FiniLabel)
        {
            ElfSection(w, plan, headers, names, finiIndex, ".fini_array", 15, 3, fini, 8, 8, 0, 0, 8);
            ElfSection(w, plan, headers, names, finiIndex + 1, ".rela.fini_array", 4, 0,
                finiRelocation, 24, 8, 8, finiIndex, 24);
            Little(w.Image + finiRelocation + 8, 0x100000001ull, 8);
            Little(w.Image + finiRelocation + 16, w.Labels[w.FiniLabel].Offset - ObjectStart, 8);
        }
        if (w.Personality)
        {
            ElfSection(w, plan, headers, names, frames, ".eh_frame", 1, 2,
                unwind.Frames, unwind.FrameBytes, 8);
            ElfSection(w, plan, headers, names, frames + 1, ".rela.eh_frame", 4, 0,
                unwind.Relocations, unwind.RelocationBytes, 8, 8, frames, 24);
        }
        if (HasStartup(w))
        {
            Little(w.Image + relocation + 8, 0x100000001ull, 8);
            Little(w.Image + relocation + 16, w.Labels[w.InitLabel].Offset - ObjectStart, 8);
        }
        if (abi) ElfSection(w, plan, headers, names, sections - 1, ".npabi.info", 1, 0, abi, AbiSize, 1);
        Little(w.Image + headers + 10 * 64 + 32, plan.End - names, 8);
        Little(w.Image, 0x00010102464c457full, 8);
        Little(w.Image + 16, 1, 2);
        Little(w.Image + 18, 62, 2);
        Little(w.Image + 20, 1, 4);
        Little(w.Image + 40, headers, 8);
        Little(w.Image + 52, 64, 2);
        Little(w.Image + 58, 64, 2);
        Little(w.Image + 60, sections, 2);
        Little(w.Image + 62, 10, 2);
        return plan.End;
    }
}
