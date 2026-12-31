/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Sections;

export namespace luna::native
{
    struct UnwindSections
    {
        Id Frames;
        Id FrameBytes;
        Id Relocations;
        Id RelocationBytes;
    };

    auto FrameAddressReference(Workspace& w, UnwindSections& out, Id site, Id target) noexcept -> void
    {
        const auto& symbol = w.Labels[target];
        Byte* entry = w.Image + out.Relocations + out.RelocationBytes;
        Little(entry, site, 8);
        Little(entry + 8, 2, 4); // R_X86_64_PC32
        Little(entry + 12, symbol.Section, 4);
        Little(entry + 16, SectionOffset(w, symbol.Section, symbol.Offset), 8);
        out.RelocationBytes += 24;
    }

    // The CIE describes the state at entry, before push rbp. Functions
    // with landing pads also specify the relative personality and LSDA.
    auto CommonFrame(Byte* bytes, bool handlers) noexcept -> void
    {
        Little(bytes, handlers ? 28 : 20, 4);
        bytes[8] = 1;
        bytes[9] = 'z';
        Id pos = 10;
        if (handlers)
        {
            bytes[pos++] = 'P';
            bytes[pos++] = 'L';
        }
        bytes[pos++] = 'R';
        bytes[pos++] = 0;
        bytes[pos++] = 1;
        bytes[pos++] = 0x78;
        bytes[pos++] = 16;
        bytes[pos++] = handlers ? 7 : 1;
        if (handlers)
        {
            bytes[pos++] = 0x1b;
            pos += 4;
            bytes[pos++] = 0x1b;
        }
        bytes[pos++] = 0x1b;
        Little(bytes + pos, 0x019008070cull, 5); // CFA=RSP+8, RIP=[CFA-8]
    }

    auto WriteFrames(Workspace& w, Sections& plan, UnwindSections& out) noexcept -> void
    {
        if (!w.Personality) return;
        Id tables = 0;
        for (Id i = 0; i < w.Compiled; ++i)
        {
            if (w.Routines[w.Queue[i]].ExceptionTable) ++tables;
        }
        out.FrameBytes = 56 + 32 * w.Compiled;
        out.Frames = Reserve(w, plan, out.FrameBytes, 8);
        out.Relocations = Reserve(w, plan, 24 * (w.Compiled + tables + 1), 8);
        if (w.Status) return;
        Byte* data = w.Image + out.Frames;
        CommonFrame(data, false);
        CommonFrame(data + 24, true);
        FrameAddressReference(w, out, 24 + 19, w.Personality);
        for (Id i = 0; i < w.Compiled; ++i)
        {
            const auto& fn = w.Routines[w.Queue[i]];
            Id start = 56 + i * 32;
            Byte* fde = data + start;
            Little(fde, 28, 4);
            Little(fde + 4, start + 4 - (fn.ExceptionTable ? 24 : 0), 4);
            FrameAddressReference(w, out, start + 8, fn.Label);
            Little(fde + 12, fn.CodeEnd - w.Labels[fn.Label].Offset, 4);
            Id pos = 17;
            if (fn.ExceptionTable)
            {
                fde[16] = 4;
                FrameAddressReference(w, out, start + pos, fn.ExceptionTable);
                pos += 4;
            }
            // At +1 the old RBP is saved at CFA-16. At +4 MOV RBP,RSP
            // establishes a stable CFA=RBP+16 throughout the call sites.
            if (!fn.Frameless) Little(fde + pos, 0x060d430286100e41ull, 8);
        }
    }
}
