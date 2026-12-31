/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Codegen.Encoding;

export namespace luna::skarn
{
    // ELF64 ET_REL, little-endian System V. All offsets are file-relative
    // except r_offset, which is relative to the relocated section.
    struct ElfObject
    {
        Encoder code;
        Index names[10];
        Index symbols[call_limit];
        Index strings[call_limit];

        auto GetField(Word x, unsigned width = 4) noexcept -> void
        {
            code.Little(x, width);
        }

        auto String(Text value, Index base) noexcept -> Index
        {
            Index offset = code.out.size - base;
            code.out.Emit(value);
            code.Byte(0);
            return offset;
        }

        auto Align() noexcept -> void
        {
            for (Index i = code.out.size % 8; i && i < 8; ++i) code.Byte(0);
        }

        auto Section(Index id, unsigned type, unsigned flags, Index start, Index size,
                     Index link, Index info, unsigned alignment, unsigned entry) noexcept -> void
        {
            GetField(names[id]); GetField(type); GetField(flags, 8); GetField(0, 8);
            GetField(start, 8); GetField(size, 8); GetField(link); GetField(info);
            GetField(alignment, 8); GetField(entry, 8);
        }

        auto GetSymbol(Index name, unsigned kind, unsigned section_id, Index size) noexcept -> void
        {
            GetField(name); GetField(kind, 2); GetField(section_id, 2); GetField(0, 8); GetField(size, 8);
        }

        auto Relocation(Index offset, unsigned kind, Index sym, Word addend) noexcept -> void
        {
            GetField(offset, 8); GetField(kind); GetField(sym); GetField(addend, 8);
        }

        auto GetUnwind(Index size) noexcept -> void
        {
            // CIE v1, zR, pcrel sdata4. CFA = rsp + 8, RIP = CFA - 8.
            GetField(20); GetField(0); GetField(0x00527a01);
            GetField(0x01107801); code.Byte(0x1b);
            GetField(0x08070c, 3); GetField(0x0190, 2); GetField(0, 2);
            // FDE. The encoder uses a fixed prologue and a single leave/ret.
            GetField(32); GetField(28); GetField(0); GetField(size); code.Byte(0);
            code.Byte(0x45); GetField(0x100e, 2); GetField(0x0286, 2);
            code.Byte(0x43); GetField(0x060d, 2);
            code.Byte(4); GetField(size - 9);
            GetField(0x08070c, 3); code.Byte(0xc6); GetField(0, 2);
        }

        auto Write(const Function& f, const LowerDriver& d, Writer& output, bool isolated = false) noexcept -> Error
        {
            code.out = output;
            GetField(0x464c457f); GetField(0x010102); GetField(0, 8);
            GetField(1, 2); GetField(62, 2); GetField(1);
            GetField(0, 8); GetField(0, 8); GetField(0, 8); GetField(0);
            GetField(64, 2); GetField(0); GetField(64, 2); GetField(code.instrument ? 10 : 9, 2); GetField(6, 2);
            auto error = code.Encode(f, d);
            if (error != Error::Ok) return error;
            Index size = code.out.size - 64;
            Align();
            Index data = code.out.size;
            if (code.instrument)
            {
                GetField(Identity(f), 8);
                GetField(f.blocks, 8);
                for (Index i = 0; i < 2 * f.blocks; ++i) GetField(0, 8);
            }
            Index str = code.out.size;
            code.Byte(0);
            Text exported = isolated ? text("skarn_lab_kernel") : f.name;
            Index name = String(exported, str);
            Index counter = code.out.size - str;
            if (code.instrument)
            {
                code.out.Emit(text("__skarn_counts_"));
                code.out.Emit(exported);
                code.Byte(0);
            }
            Index next = code.instrument ? 4u : 3u;
            for (Index i = 0; i < f.calls; ++i)
            {
                if (code.calls[i] == none) continue;
                Text callee = f.sites[i].symbol;
                symbols[i] = Equal(f.name, callee) ? 2u : none;
                for (Index j = 0; j < i; ++j)
                    if (code.calls[j] != none && Equal(callee, f.sites[j].symbol)) symbols[i] = symbols[j];
                if (symbols[i] == none)
                {
                    symbols[i] = next++;
                    strings[i] = String(callee, str);
                }
            }
            Index strsize = code.out.size - str;
            Align();
            Index sym = code.out.size;
            GetSymbol(0, 0, 0, 0);
            GetSymbol(0, 3, 1, 0);
            GetSymbol(name, 0x12, 1, size);
            // STB_GLOBAL, STT_OBJECT, STV_PROTECTED. References bind locally.
            if (code.instrument) GetSymbol(counter, 0x311, 9, str - data);
            next = code.instrument ? 4u : 3u;
            for (Index i = 0; i < f.calls; ++i)
            {
                if (code.calls[i] == none || symbols[i] != next) continue;
                GetSymbol(strings[i], 0x10, 0, 0);
                ++next;
            }
            Index rel = code.out.size;
            for (Index i = 0; i < f.calls; ++i)
                if (code.calls[i] != none) Relocation(code.calls[i] - 64, 4, symbols[i], Word(0) - 4);
            if (code.instrument)
                for (Index i = 0; i < 2 * f.blocks; ++i)
                    if (code.counters[i] != none)
                        Relocation(code.counters[i] - 64, 2, 3, 12 + 8 * i);
            Index eh = code.out.size;
            GetUnwind(size);
            Index ehsize = code.out.size - eh;
            Align();
            Index ehrel = code.out.size;
            Relocation(32, 2, 1, 0);
            Index shstr = code.out.size;
            names[0] = 0;
            code.Byte(0);
            names[1] = String(text(".text"), shstr);
            names[2] = String(text(".rela.text"), shstr);
            names[3] = String(text(".symtab"), shstr);
            names[4] = String(text(".strtab"), shstr);
            names[5] = String(text(".note.GNU-stack"), shstr);
            names[6] = String(text(".shstrtab"), shstr);
            names[7] = String(text(".eh_frame"), shstr);
            names[8] = String(text(".rela.eh_frame"), shstr);
            if (code.instrument) names[9] = String(text(".data.skarn"), shstr);
            Index shsize = code.out.size - shstr;
            Align();
            code.Patch(40, code.out.size);
            Section(0, 0, 0, 0, 0, 0, 0, 0, 0);
            Section(1, 1, 6, 64, size, 0, 0, 16, 0);
            Section(2, 4, 64, rel, eh - rel, 3, 1, 8, 24);
            Section(3, 2, 0, sym, rel - sym, 4, 2, 8, 24);
            Section(4, 3, 0, str, strsize, 0, 0, 1, 0);
            Section(5, 1, 0, shstr, 0, 0, 0, 1, 0);
            Section(6, 3, 0, shstr, shsize, 0, 0, 1, 0);
            Section(7, 1, 2, eh, ehsize, 0, 0, 8, 0);
            Section(8, 4, 64, ehrel, 24, 3, 7, 8, 24);
            if (code.instrument) Section(9, 1, 3, data, str - data, 0, 0, 8, 0);
            if (code.out.full) return Error::Limit;
            output = code.out;
            return Error::Ok;
        }
    };
}
