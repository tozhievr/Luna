/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Sections;

export namespace luna::native
{
    auto CoffSection(Workspace& w, const Sections& plan, Id index,
        const char* name, Id flags) noexcept -> void
    {
        Byte* header = w.Image + 20 + 40 * (index - 1);
        CopyName(header, name, Length(name));
        Little(header + 16, plan.Sizes[index], 4);
        if (plan.Sizes[index]) Little(header + 20, plan.Starts[index], 4);
        if (plan.Counts[index]) Little(header + 24, plan.Relocations[index], 4);
        Little(header + 32, plan.Counts[index], 2);
        Little(header + 36, flags, 4);
        Byte* entry = w.Image + plan.Symbols + 18 * (index - 1);
        CopyName(entry, name, Length(name));
        Little(entry + 12, index, 2);
        entry[16] = 3; // IMAGE_SYM_CLASS_STATIC
    }

    auto CoffObject(Workspace& w) noexcept -> Id
    {
        Sections plan{};
        PrepareSections(w, plan, true);
        Id abi = WriteAbiInfo(w, plan, true);
        Id count = 4 + plan.Globals;
        plan.Symbols = Reserve(w, plan, 18 * count, 4);
        plan.Strings = Reserve(w, plan, abi ? 16 : 4, 1);
        if (w.Status) return 0;
        Little(w.Image, 0x8664, 2);
        Little(w.Image + 2, abi ? 5 : 4, 2);
        Little(w.Image + 8, plan.Symbols, 4);
        Little(w.Image + 12, count, 4);
        CoffSection(w, plan, 1, ".text", 0x60500020u);
        CoffSection(w, plan, 2, ".rdata", 0x40d00040u);
        CoffSection(w, plan, 3, ".data", 0xc0d00040u);
        CoffSection(w, plan, 4, ".bss", 0xc0d00080u);
        if (abi)
        {
            // COFF names longer than 8 bytes use /offset in the string
            // table. Keep existing section symbols and relocations stable.
            Byte* header = w.Image + 20 + 4 * 40;
            CopyName(header, "/4", 2);
            Little(header + 16, AbiSize, 4);
            Little(header + 20, abi, 4);
            Little(header + 36, 0x40100240u, 4);
            CopyName(w.Image + plan.Strings + 4, ".npabi.info", 12);
        }
        Id number = 4;
        for (Id i = 1; i <= w.LabelCount && !w.Status; ++i)
        {
            auto& label = w.Labels[i];
            if (!label.Name || w.LinkNames[label.Name] != i) continue;
            label.Symbol = number++;
            Byte* entry = w.Image + plan.Symbols + label.Symbol * 18;
            const auto& name = w.Stream[label.Name];
            if (name.Length <= 8) CopyName(entry, w.Source + name.Begin, name.Length);
            else Little(entry + 4, SymbolName(w, plan, label.Name), 4);
            // The value of an undefined external gives the common size.
            Little(entry + 8, SectionOffset(w, label.Section, label.Offset), 4);
            Little(entry + 12, label.Section, 2);
            if (label.Section == TextSection) Little(entry + 14, 32, 2);
            entry[16] = 2; // IMAGE_SYM_CLASS_EXTERNAL
        }
        Little(w.Image + plan.Strings, plan.End - plan.Strings, 4);
        WriteRelocations(w, plan, true);
        return plan.End;
    }
}
