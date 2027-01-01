/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Functions;

export namespace luna::native
{
    // Section numbers match the first four ELF section indices and COFF
    // section numbers. Offsets in the front end are relative to the pools.
    struct Sections
    {
        Id Starts[5];
        Id Sizes[5];
        Id Relocations[5];
        Id Counts[5];
        Id Globals;
        Id Symbols;
        Id Strings;
        Id StringSize;
        Id End;
    };

    auto SectionOffset(Workspace& w, Id section, Id offset) noexcept -> Id
    {
        if (section == TextSection) return offset - ObjectStart;
        if (section == DataSection) return offset + Align(w.DataSize, 4096) - DataLimit;
        return offset;
    }

    auto Reserve(Workspace& w, Sections& plan, Id bytes, Id alignment) noexcept -> Id
    {
        Id start = Align(plan.End, alignment);
        if (start > ImageLimit || bytes > ImageLimit - start)
            return Limit(w, "relocatable object exceeds image storage");
        plan.End = start + bytes;
        return start;
    }

    auto CopyName(Byte* dest, const char* text, Id n) noexcept -> void
    {
        for (Id i = 0; i < n; ++i) dest[i] = static_cast<Byte>(text[i]);
    }

    auto PrepareSections(Workspace& w, Sections& plan, bool coff, Id header = ObjectStart) noexcept -> void
    {
        bool mach = header != ObjectStart;
        Id alignment = mach ? 4096 : 16;
        plan.End = w.CodeSize + header - ObjectStart;
        plan.Starts[TextSection] = header;
        plan.Sizes[TextSection] = w.CodeSize - ObjectStart;
        plan.Sizes[ConstSection] = w.ReadOnlySize;
        plan.Sizes[DataSection] = Align(w.DataSize, 4096);
        plan.Sizes[ZeroSection] = w.ZeroSize;
        plan.Starts[ConstSection] = Reserve(w, plan, w.ReadOnlySize, alignment);
        plan.Starts[DataSection] = Reserve(w, plan, plan.Sizes[DataSection], alignment);
        if (w.Status) return;
        for (Id i = 0; i < w.ReadOnlySize; ++i)
            w.Image[plan.Starts[ConstSection] + i] = w.Data[i];
        Id base = plan.Starts[DataSection] + plan.Sizes[DataSection] - w.DataSize;
        for (Id i = 0; i < w.DataSize; ++i)
            w.Image[base + i] = w.Data[DataLimit - w.DataSize + i];

        // A declaration and its definition can enter through separate
        // module paths. Refer to a single external symbol in either case.
        for (Id i = 1; i <= w.LabelCount && !w.Status; ++i)
        {
            const auto& label = w.Labels[i];
            if (!label.Name) continue;
            if (label.Name >= TokenLimit)
            {
                Fail(w, "invalid external symbol name");
                return;
            }
            auto& canonical = w.LinkNames[label.Name];
            if (!canonical) ++plan.Globals;
            else if (label.Section && w.Labels[canonical].Section)
                Fail(w, "duplicate external definition");
            if (!canonical || label.Section || (label.CommonAlignment && !w.Labels[canonical].Section))
                canonical = i;
        }

        for (Id i = 0; i < w.Fixups && !w.Status; ++i)
        {
            const auto& ref = w.References[i];
            const auto& label = w.Labels[ref.Target];
            if (!label.Section && !label.Name) Fail(w, "unbound object relocation");
            if (!ref.Section && label.Section == TextSection)
                Little(w.Image + ref.Site, label.Offset + ref.Addend - ref.Site - 4, 4);
            else ++plan.Counts[ref.Section ? ref.Section : TextSection];
        }
        for (Id i = 1; i <= 3; ++i)
        {
            Id count = plan.Counts[i];
            if (coff && count > 65535) Fail(w, "too many COFF relocations");
            plan.Relocations[i] = Reserve(w, plan, count * (coff ? 10 : mach ? 8 : 24), 8);
        }
    }

    // NPABI v1, epoch 1, default platform calling convention. These
    // identifiers are the two x86-64 records from npabi::MakeInfo.
    constexpr Id AbiSize = 22;

    auto WriteAbiInfo(Workspace& w, Sections& plan, bool coff) noexcept -> Id
    {
        if (!(w.Options & AbiInfo)) return 0;
        Id at = Reserve(w, plan, AbiSize, 1);
        if (w.Status) return 0;
        const char* hex = coff ? "4e5041424901fd5841bf6e30ccfbaf53bc05f130d3ba"
            : "4e5041424901501e871f9450a6cf184bee8f965fd958";
        for (Id i = 0; i < AbiSize; ++i)
            w.Image[at + i] = static_cast<Byte>(Hex(hex[2 * i]) * 16 + Hex(hex[2 * i + 1]));
        return at;
    }

    auto SymbolName(Workspace& w, Sections& plan, Id name) noexcept -> Id
    {
        const auto& token = w.Stream[name];
        Id start = Reserve(w, plan, token.Length + 1, 1);
        if (w.Status) return 0;
        CopyName(w.Image + start, w.Source + token.Begin, token.Length);
        return start - plan.Strings;
    }

    auto WriteRelocations(Workspace& w, Sections& plan, bool coff) noexcept -> void
    {
        Id used[5]{};
        for (Id i = 0; i < w.Fixups && !w.Status; ++i)
        {
            const auto& ref = w.References[i];
            const auto& label = w.Labels[ref.Target];
            if (!ref.Section && label.Section == TextSection) continue;
            Id section = ref.Section ? ref.Section : TextSection;
            Id site = SectionOffset(w, section, ref.Site);
            Id symbol = label.Section;
            Word addend = static_cast<Signed>(static_cast<int>(ref.Addend));
            if (symbol)
            {
                addend += SectionOffset(w, symbol, label.Offset);
                if (coff) --symbol;
            }
            else symbol = w.Labels[w.LinkNames[label.Name]].Symbol;
            Id index = used[section]++;
            Byte* record = w.Image + plan.Relocations[section] + index * (coff ? 10 : 24);
            if (coff)
            {
                Little(record, site, 4);
                Little(record + 4, symbol, 4);
                Little(record + 8, ref.Section ? 1 : 4, 2); // ADDR64 or REL32
                Little(w.Image + plan.Starts[section] + site, addend, ref.Section ? 8 : 4);
            }
            else
            {
                Little(record, site, 8);
                Little(record + 8, ref.Section ? 1 : 2, 4); // R_X86_64_64 or PC32
                Little(record + 12, symbol, 4);
                Little(record + 16, ref.Section ? addend : addend - 4, 8);
            }
        }
    }
}
