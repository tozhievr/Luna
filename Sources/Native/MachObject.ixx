/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.MachO;

export namespace luna::native
{
    // Use four private section symbols as relocation anchors. The N_SECT
    // values and section addresses are relative to the start of __text.
    auto MachSymbol(Workspace& w, Sections& plan, Id number, Id section, Id offset,
        const char* name, Id length, bool external) noexcept -> void
    {
        Id start = Reserve(w, plan, length + (external ? 2 : 1), 1);
        if (w.Status) return;
        Byte* entry = w.Image + plan.Symbols + 16 * number;
        Little(entry, start - plan.Strings, 4);
        if (external) w.Image[start++] = '_';
        CopyName(w.Image + start, name, length);
        entry[4] = static_cast<Byte>((section ? 14 : 0) | (external ? 1 : 0));
        entry[5] = static_cast<Byte>(section);
        if (section) Little(entry + 8, plan.Starts[section] - DarwinHeader + offset, 8);
    }

    auto MachObjectSection(Workspace& w, Sections& plan, Byte* segment, Id section,
        const char* name, const char* group, Id flags) noexcept -> void
    {
        Byte* entry = segment + 72 + (section - 1) * 80;
        CopyName(entry, name, Length(name));
        CopyName(entry + 16, group, Length(group));
        Little(entry + 32, plan.Starts[section] - DarwinHeader, 8);
        Little(entry + 40, plan.Sizes[section], 8);
        if (section != ZeroSection) Little(entry + 48, plan.Starts[section], 4);
        Little(entry + 52, section == TextSection ? 4 : 12, 4);
        if (plan.Counts[section]) Little(entry + 56, plan.Relocations[section], 4);
        Little(entry + 60, plan.Counts[section], 4);
        Little(entry + 64, flags, 4);
        MachSymbol(w, plan, section - 1, section, 0, name, Length(name), false);
    }

    auto MachRelocations(Workspace& w, const Sections& plan) noexcept -> void
    {
        Id used[5]{};
        for (Id i = w.Fixups; i && !w.Status; --i)
        {
            const auto& ref = w.References[i - 1];
            const auto& label = w.Labels[ref.Target];
            if (!ref.Section && label.Section == TextSection) continue;
            Id section = ref.Section ? ref.Section : TextSection;
            Id site = SectionOffset(w, section, ref.Site);
            Id symbol = 0;
            Word addend = static_cast<Signed>(static_cast<int>(ref.Addend));
            if (label.Section)
            {
                symbol = label.Section - 1;
                addend += SectionOffset(w, label.Section, label.Offset);
            }
            else symbol = w.Labels[w.LinkNames[label.Name]].Symbol;

            // Mach-O stores addends in the relocated bytes. Branches can
            // bind through a stub, ordinary RIP-relative references cannot.
            Byte* location = w.Image + plan.Starts[section] + site;
            Id flags = 0x0e000000; // UNSIGNED, 8 bytes, external symbol
            if (!ref.Section)
            {
                Byte op = site ? location[-1] : 0;
                flags = op == 0xe8 || op == 0xe9 ? 0x2d000000 : 0x1d000000;
            }
            Byte* record = w.Image + plan.Relocations[section] + 8 * used[section]++;
            Little(record, site, 4);
            Little(record + 4, flags | symbol, 4);
            Little(location, addend, ref.Section ? 8 : 4);
        }
    }

    auto MachObject(Workspace& w) noexcept -> Id
    {
        Sections plan{};
        PrepareSections(w, plan, false, DarwinHeader);
        if (w.Status) return 0;
        plan.Starts[ZeroSection] = plan.Starts[DataSection] + plan.Sizes[DataSection];
        Id fileSize = plan.Starts[ZeroSection] - DarwinHeader;
        Id count = 4 + plan.Globals;
        plan.Symbols = Reserve(w, plan, 16 * count, 8);
        plan.Strings = Reserve(w, plan, 1, 1);
        if (w.Status) return 0;
        for (Id i = plan.Sizes[TextSection]; i; --i)
            w.Image[DarwinHeader + i - 1] = w.Image[ObjectStart + i - 1];
        for (Id i = 0; i < DarwinHeader; ++i) w.Image[i] = 0;

        Little(w.Image, 0xfeedfacfu, 4);
        Little(w.Image + 4, 0x01000007, 4);
        Little(w.Image + 8, 3, 4);
        Little(w.Image + 12, 1, 4); // MH_OBJECT
        Little(w.Image + 16, 4, 4);
        Id cursor = 32;
        Byte* segment = MachSegment(w, cursor, "", 0, fileSize + w.ZeroSize,
            DarwinHeader, fileSize, 7, 7, 4);
        MachObjectSection(w, plan, segment, 1, "__text", "__TEXT", 0x80000400u);
        MachObjectSection(w, plan, segment, 2, "__const", "__TEXT", 0);
        MachObjectSection(w, plan, segment, 3, "__data", "__DATA", 0);
        MachObjectSection(w, plan, segment, 4, "__bss", "__DATA", 1);
        Id number = 4;
        Id external = 4;
        for (Id pass = 0; pass < 2 && !w.Status; ++pass)
        {
            for (Id i = 1; i <= w.LabelCount && !w.Status; ++i)
            {
                auto& label = w.Labels[i];
                if (!label.Name || w.LinkNames[label.Name] != i) continue;
                if (pass == 0 ? !label.Section : label.Section != 0) continue;
                const auto& name = w.Stream[label.Name];
                label.Symbol = number++;
                MachSymbol(w, plan, label.Symbol, label.Section,
                    SectionOffset(w, label.Section, label.Offset), w.Source + name.Begin, name.Length, true);
                if (label.CommonAlignment)
                {
                    Byte* entry = w.Image + plan.Symbols + 16 * label.Symbol;
                    Id power = 0;
                    for (Id a = label.CommonAlignment; a > 1; a >>= 1) ++power;
                    if (power > 15) return Fail(w, "Mach-O common data alignment exceeds 32768 bytes");
                    entry[7] = static_cast<Byte>(power);
                    Little(entry + 8, label.Offset, 8);
                }
            }
            if (!pass) external = number;
        }
        if (w.Status) return 0;
        Byte* platform = MachCommand(w, cursor, 0x32, 24);
        Little(platform + 8, 1, 4);
        Little(platform + 12, 0x000b0000, 4);
        Byte* table = MachCommand(w, cursor, 2, 24);
        Little(table + 8, plan.Symbols, 4);
        Little(table + 12, count, 4);
        Little(table + 16, plan.Strings, 4);
        Little(table + 20, plan.End - plan.Strings, 4);
        Byte* dynamic = MachCommand(w, cursor, 0x0b, 80);
        Little(dynamic + 12, 4, 4);
        Little(dynamic + 16, 4, 4);
        Little(dynamic + 20, external - 4, 4);
        Little(dynamic + 24, external, 4);
        Little(dynamic + 28, count - external, 4);
        Little(w.Image + 20, cursor - 32, 4);
        MachRelocations(w, plan);
        return plan.End;
    }
}
