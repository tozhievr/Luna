export module light.cg.obj;

import std;
export import light.cg.mc;
import light.npabi;

export namespace light::codegen
{
    enum class ObjMachine : std::uint8_t
    {
        X86_64,
    };

    namespace detail
    {
        [[nodiscard]] constexpr std::uint32_t coff_align_flag(
            std::uint32_t alignment
        ) noexcept
        {
            std::uint32_t log2 = 0;
            while ((1u << log2) < alignment && log2 < 13u)
            {
                ++log2;
            }
            return (log2 + 1u) << 20;
        }
    }  // namespace detail

    inline bool write_coff(
        MCModule const& mc,
        ObjMachine      machine,
        ByteBuffer&     out,
        Diag*           diag = nullptr
    )
    {
        constexpr std::uint16_t coff_machine_amd64 = 0x8664;
        constexpr std::uint32_t scn_code           = 0x00000020u;
        constexpr std::uint32_t scn_initialized    = 0x00000040u;
        constexpr std::uint32_t scn_uninitialized  = 0x00000080u;
        constexpr std::uint32_t scn_exec           = 0x20000000u;
        constexpr std::uint32_t scn_read           = 0x40000000u;
        constexpr std::uint32_t scn_write          = 0x80000000u;
        constexpr std::uint16_t rel_amd64_addr64   = 1;
        constexpr std::uint16_t rel_amd64_rel32    = 4;

        struct CoffSecInfo
        {
            std::string_view name;
            std::uint32_t    flags;
        };

        constexpr std::array<CoffSecInfo, mc_section_count> layout{{
            {".text", scn_code | scn_exec | scn_read},
            {".data", scn_initialized | scn_read | scn_write},
            {".rdata", scn_initialized | scn_read},
            {".bss", scn_uninitialized | scn_read | scn_write},
            {".tls", scn_initialized | scn_read | scn_write},
        }};

        if (machine != ObjMachine::X86_64)
        {
            diag_emit(
                diag,
                DiagCode::TargetUnknownArchitecture,
                "coff: unsupported machine"
            );
            return false;
        }

        std::array<std::uint32_t, mc_section_count> section_number{};
        std::array<std::uint32_t, mc_section_count> present{};
        std::uint32_t                               present_count = 0;
        std::array<std::uint32_t, mc_section_count> reloc_count{};
        std::array<std::uint32_t, mc_section_count> raw_size{};
        std::array<std::uint32_t, mc_section_count> raw_offset{};
        std::array<std::uint32_t, mc_section_count> reloc_offset{};

        auto const npabi_bytes =
            mc.has_npabi_info
                ? mc.npabi_info
                : light::npabi::MakeInfo(light::npabi::Profile::WinX64);
        constexpr std::uint32_t npabi_size =
            static_cast<std::uint32_t>(light::npabi::kInfoSize);

        for (auto const& r : mc.relocs)
        {
            ++reloc_count[r.section];
        }
        for (std::uint32_t id = 0; id < mc_section_count; ++id)
        {
            raw_size[id] =
                (id == static_cast<std::uint32_t>(SectionId::Bss))
                    ? mc.bss_size
                    : static_cast<std::uint32_t>(mc.sections[id].size());
            if (raw_size[id] != 0
                || id == static_cast<std::uint32_t>(SectionId::Text))
            {
                present[present_count++] = id;
                section_number[id]       = present_count;
            }
            if (reloc_count[id] > 0xFFFFu)
            {
                diag_error_msg(
                    diag,
                    "coff: too many relocations in one section"
                );
                return false;
            }
        }
        std::uint32_t const total_sections =
            present_count + 1u;  // + .npabi.info

        std::array<ByteBuffer, mc_section_count> patched;
        for (std::uint32_t id = 0; id < mc_section_count; ++id)
        {
            if (id != static_cast<std::uint32_t>(SectionId::Bss)
                && raw_size[id] != 0)
            {
                patched[id].push_bytes(mc.sections[id].view());
            }
        }
        for (auto const& r : mc.relocs)
        {
            std::uint8_t* field = patched[r.section].data() + r.offset;
            if (r.kind == RelocKind::Abs64)
            {
                auto const val = static_cast<std::uint64_t>(r.addend);
                std::memcpy(field, &val, 8);
            }
            else
            {
                std::int64_t const inline_val = r.addend + 4;
                auto const narrow = static_cast<std::int32_t>(inline_val);
                if (inline_val != narrow)
                {
                    diag_emit(
                        diag,
                        DiagCode::BackendRelocationOverflow,
                        "coff: relocation addend out of range"
                    );
                    return false;
                }
                std::memcpy(field, &narrow, 4);
            }
        }

        // LTO leaves slots for discarded functions. COFF rejects undefined
        // static definitions, and inventing externals creates phantom imports.
        // Compact the symbol table and translate every relocation index.
        std::vector<bool> referenced(mc.symbols.size(), false);
        for (auto const& relocation : mc.relocs)
        {
            if (relocation.symbol >= referenced.size())
                return false;
            referenced[relocation.symbol] = true;
        }
        std::vector<std::uint32_t> indices(mc.symbols.size(), 0xffffffffu);
        std::uint32_t symbol_count = 0;
        ByteBuffer                 string_table;
        std::vector<std::uint32_t> name_offsets(mc.symbols.size(), 0u);
        string_table.push_u32(0);
        std::uint32_t const npabi_name_off =
            static_cast<std::uint32_t>(string_table.size());
        string_table.push_text(".npabi.info");
        string_table.push_u8(0);
        for (std::size_t i = 0; i < mc.symbols.size(); ++i)
        {
            if (mc.symbols[i].section == section_undefined && !referenced[i])
                continue;
            indices[i] = symbol_count++;
            std::string_view const name =
                mc.symbol_name(static_cast<std::uint32_t>(i));
            if (name.size() > 8u)
            {
                name_offsets[i] =
                    static_cast<std::uint32_t>(string_table.size());
                string_table.push_text(name);
                string_table.push_u8(0);
            }
        }
        string_table.patch_u32(
            0,
            static_cast<std::uint32_t>(string_table.size())
        );

        std::uint32_t cursor = 20u + 40u * total_sections;
        for (std::uint32_t slot = 0; slot < present_count; ++slot)
        {
            std::uint32_t const id = present[slot];
            if (id != static_cast<std::uint32_t>(SectionId::Bss)
                && raw_size[id] != 0)
            {
                cursor         = align_up_u32(cursor, 4u);
                raw_offset[id] = cursor;
                cursor += raw_size[id];
            }
        }
        cursor                               = align_up_u32(cursor, 4u);
        std::uint32_t const npabi_raw_offset = cursor;
        cursor += npabi_size;
        for (std::uint32_t slot = 0; slot < present_count; ++slot)
        {
            std::uint32_t const id = present[slot];
            if (reloc_count[id] != 0)
            {
                cursor           = align_up_u32(cursor, 4u);
                reloc_offset[id] = cursor;
                cursor += reloc_count[id] * 10u;
            }
        }
        cursor = align_up_u32(cursor, 4u);

        // Header.
        out.push_u16(coff_machine_amd64);
        out.push_u16(static_cast<std::uint16_t>(total_sections));
        out.push_u32(0);
        out.push_u32(cursor);
        out.push_u32(symbol_count);
        out.push_u16(0);
        out.push_u16(0);

        for (std::uint32_t slot = 0; slot < present_count; ++slot)
        {
            std::uint32_t const id   = present[slot];
            auto const&         info = layout[id];
            char                name[8]{};
            std::memcpy(
                name,
                info.name.data(),
                std::min<std::size_t>(8u, info.name.size())
            );
            out.push_bytes(name, 8);
            out.push_u32(0);
            out.push_u32(0);
            out.push_u32(raw_size[id]);
            out.push_u32(raw_offset[id]);
            out.push_u32(reloc_offset[id]);
            out.push_u32(0);
            out.push_u16(static_cast<std::uint16_t>(reloc_count[id]));
            out.push_u16(0);
            out.push_u32(
                info.flags | detail::coff_align_flag(mc.alignment[id])
            );
        }
        {
            char              npabi_hdr_name[8]{};
            std::string const slash_off = std::format("/{}", npabi_name_off);
            std::memcpy(
                npabi_hdr_name,
                slash_off.data(),
                std::min<std::size_t>(8u, slash_off.size())
            );
            out.push_bytes(npabi_hdr_name, 8);
            out.push_u32(0);
            out.push_u32(0);
            out.push_u32(npabi_size);
            out.push_u32(npabi_raw_offset);
            out.push_u32(0);
            out.push_u32(0);
            out.push_u16(0);
            out.push_u16(0);
            out.push_u32(
                scn_initialized | scn_read | 0x00000200u
                | detail::coff_align_flag(1u)
            );
        }

        for (std::uint32_t slot = 0; slot < present_count; ++slot)
        {
            std::uint32_t const id = present[slot];
            if (id != static_cast<std::uint32_t>(SectionId::Bss)
                && raw_size[id] != 0)
            {
                out.align(4u);
                out.push_bytes(patched[id].view());
            }
        }
        out.align(4u);
        out.push_bytes(npabi_bytes.data(), npabi_bytes.size());

        for (std::uint32_t slot = 0; slot < present_count; ++slot)
        {
            std::uint32_t const id = present[slot];
            if (reloc_count[id] == 0)
            {
                continue;
            }
            out.align(4u);
            for (auto const& r : mc.relocs)
            {
                if (r.section != id)
                {
                    continue;
                }
                out.push_u32(r.offset);
                out.push_u32(indices[r.symbol]);
                out.push_u16(
                    r.kind == RelocKind::Abs64 ? rel_amd64_addr64
                                               : rel_amd64_rel32
                );
            }
        }

        out.align(4u);
        for (std::size_t i = 0; i < mc.symbols.size(); ++i)
        {
            if (indices[i] == 0xffffffffu)
                continue;
            MCSymbol const&        sym = mc.symbols[i];
            std::string_view const name =
                mc.symbol_name(static_cast<std::uint32_t>(i));
            bool const defined = (sym.section != section_undefined);
            if (name.size() <= 8u)
            {
                char short_name[8]{};
                std::memcpy(short_name, name.data(), name.size());
                out.push_bytes(short_name, 8);
            }
            else
            {
                out.push_u32(0);
                out.push_u32(name_offsets[i]);
            }
            out.push_u32(defined ? sym.offset : 0u);
            out.push_u16(
                static_cast<std::uint16_t>(
                    defined ? section_number[sym.section] : 0u
                )
            );
            out.push_u16(sym.is_function ? 0x20u : 0u);
            out.push_u8(defined && sym.binding == Binding::Local ? 3u : 2u);
            out.push_u8(0);
        }
        out.push_bytes(string_table.view());
        return true;
    }

    inline bool write_elf64(
        MCModule const& mc,
        ObjMachine      machine,
        ByteBuffer&     out,
        Diag*           diag = nullptr
    )
    {
        constexpr std::uint16_t elf_em_x86_64  = 62;
        constexpr std::uint32_t r_x86_64_64    = 1;
        constexpr std::uint32_t r_x86_64_pc32  = 2;
        constexpr std::uint32_t r_x86_64_plt32 = 4;

        enum ElfSec
        {
            S_NULL,
            S_TEXT,
            S_DATA,
            S_RODATA,
            S_BSS,
            S_NOTE,
            S_NPABI_INFO,
            S_RELA_TEXT,
            S_RELA_DATA,
            S_RELA_RODATA,
            S_SYMTAB,
            S_STRTAB,
            S_SHSTRTAB,
            S_COUNT
        };

        struct ElfSection
        {
            std::string_view name;
            std::uint32_t    type  = 0;
            std::uint64_t    flags = 0;
            ByteBuffer       data;
            std::uint32_t    link          = 0;
            std::uint32_t    info          = 0;
            std::uint64_t    align         = 0;
            std::uint64_t    entsize       = 0;
            std::uint64_t    size_override = 0;
            std::uint32_t    name_offset   = 0;
            std::uint64_t    offset        = 0;
        };

        if (machine != ObjMachine::X86_64)
        {
            diag_error_msg(diag, "elf: unsupported machine");
            return false;
        }

        std::array<ElfSection, S_COUNT> sections{};
        sections[S_TEXT] = {
            ".text",
            1,
            6,
            {},
            0,
            0,
            mc.alignment[static_cast<std::size_t>(SectionId::Text)]
        };
        sections[S_DATA] = {
            ".data",
            1,
            3,
            {},
            0,
            0,
            mc.alignment[static_cast<std::size_t>(SectionId::Data)]
        };
        sections[S_RODATA] = {
            ".rodata",
            1,
            2,
            {},
            0,
            0,
            mc.alignment[static_cast<std::size_t>(SectionId::RoData)]
        };
        sections[S_BSS] = {
            ".bss",
            8,
            3,
            {},
            0,
            0,
            mc.alignment[static_cast<std::size_t>(SectionId::Bss)],
            0,
            mc.bss_size
        };
        sections[S_NOTE] = {".note.GNU-stack", 1, 0, {}, 0, 0, 1};
        {
            auto const npabi_elf =
                mc.has_npabi_info
                    ? mc.npabi_info
                    : light::npabi::MakeInfo(light::npabi::Profile::SysV64);
            sections[S_NPABI_INFO] = {".npabi.info", 1, 0, {}, 0, 0, 1};
            sections[S_NPABI_INFO].data.push_bytes(
                npabi_elf.data(),
                npabi_elf.size()
            );
        }
        sections[S_RELA_TEXT]   = {".rela.text", 4, 0x40, {}, 0, 0, 8, 24};
        sections[S_RELA_DATA]   = {".rela.data", 4, 0x40, {}, 0, 0, 8, 24};
        sections[S_RELA_RODATA] = {".rela.rodata", 4, 0x40, {}, 0, 0, 8, 24};
        sections[S_SYMTAB]      = {".symtab", 2, 0, {}, 0, 0, 8, 24};
        sections[S_STRTAB]      = {".strtab", 3, 0, {}, 0, 0, 1};
        sections[S_SHSTRTAB]    = {".shstrtab", 3, 0, {}, 0, 0, 1};

        constexpr std::array<SectionId, 3> mc_for{
            SectionId::Text,
            SectionId::Data,
            SectionId::RoData
        };
        for (std::size_t i = 0; i < 3; ++i)
        {
            sections[S_TEXT + i].data.push_bytes(
                mc.sections[static_cast<std::size_t>(mc_for[i])].view()
            );
        }

        std::vector<std::uint32_t> elf_index(mc.symbols.size(), 0u);
        ByteBuffer                 strtab;
        strtab.push_u8(0);
        sections[S_SYMTAB].data.push_zeros(24);
        std::uint32_t symbol_count = 1;
        std::uint32_t first_global = 1;

        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1)
            {
                first_global = symbol_count;
            }
            for (std::size_t i = 0; i < mc.symbols.size(); ++i)
            {
                MCSymbol const& sym = mc.symbols[i];
                bool const      is_local =
                    (sym.binding == Binding::Local
                     && sym.section != section_undefined);
                if (is_local != (pass == 0))
                {
                    continue;
                }
                std::string_view const name =
                    mc.symbol_name(static_cast<std::uint32_t>(i));
                auto const name_offset =
                    static_cast<std::uint32_t>(strtab.size());
                strtab.push_text(name);
                strtab.push_u8(0);
                std::uint16_t const sec_idx =
                    sym.section == section_undefined ? 0
                    : sym.section == static_cast<std::uint8_t>(SectionId::Text)
                        ? S_TEXT
                    : sym.section == static_cast<std::uint8_t>(SectionId::Data)
                        ? S_DATA
                    : sym.section
                            == static_cast<std::uint8_t>(SectionId::RoData)
                        ? S_RODATA
                        : S_BSS;
                std::uint8_t const type = sym.section == section_undefined ? 0u
                                          : sym.is_function                ? 2u
                                                                           : 1u;
                std::uint8_t const bind =
                    sym.binding == Binding::Local
                        ? (sym.section == section_undefined ? 1u : 0u)
                    : sym.binding == Binding::Weak ? 2u
                                                   : 1u;
                sections[S_SYMTAB].data.push_u32(name_offset);
                sections[S_SYMTAB].data.push_u8(
                    static_cast<std::uint8_t>((bind << 4) | type)
                );
                sections[S_SYMTAB].data.push_u8(0);
                sections[S_SYMTAB].data.push_u16(sec_idx);
                sections[S_SYMTAB].data.push_u64(
                    sym.section == section_undefined ? 0ull : sym.offset
                );
                sections[S_SYMTAB].data.push_u64(sym.size);
                elf_index[i] = symbol_count++;
            }
            if (pass == 0)
            {
                first_global = symbol_count;
            }
        }

        sections[S_SYMTAB].link = S_STRTAB;
        sections[S_SYMTAB].info = first_global;
        sections[S_STRTAB].data.push_bytes(strtab.view());

        for (auto const& r : mc.relocs)
        {
            std::uint32_t const target =
                r.section == static_cast<std::uint8_t>(SectionId::Text)
                    ? S_RELA_TEXT
                : r.section == static_cast<std::uint8_t>(SectionId::Data)
                    ? S_RELA_DATA
                    : S_RELA_RODATA;
            std::uint32_t const type = r.kind == RelocKind::Abs64 ? r_x86_64_64
                                       : r.kind == RelocKind::Plt32
                                           ? r_x86_64_plt32
                                           : r_x86_64_pc32;
            sections[target].data.push_u64(r.offset);
            sections[target].data.push_u64(
                (static_cast<std::uint64_t>(elf_index[r.symbol]) << 32) | type
            );
            sections[target].data.push_u64(
                static_cast<std::uint64_t>(r.addend)
            );
        }

        sections[S_RELA_TEXT].link   = S_SYMTAB;
        sections[S_RELA_DATA].link   = S_SYMTAB;
        sections[S_RELA_RODATA].link = S_SYMTAB;
        sections[S_RELA_TEXT].info   = S_TEXT;
        sections[S_RELA_DATA].info   = S_DATA;
        sections[S_RELA_RODATA].info = S_RODATA;

        ByteBuffer shstrtab;
        shstrtab.push_u8(0);
        for (std::size_t i = 1; i < S_COUNT; ++i)
        {
            sections[i].name_offset =
                static_cast<std::uint32_t>(shstrtab.size());
            shstrtab.push_text(sections[i].name);
            shstrtab.push_u8(0);
        }
        sections[S_SHSTRTAB].data.push_bytes(shstrtab.view());

        std::uint64_t cursor = 64;
        for (std::size_t i = 1; i < S_COUNT; ++i)
        {
            std::uint64_t const al =
                sections[i].align == 0 ? 1ull : sections[i].align;
            cursor             = align_up_u64(cursor, al);
            sections[i].offset = cursor;
            if (sections[i].type != 8u)
            {
                cursor += sections[i].data.size();
            }
        }
        cursor = align_up_u64(cursor, 8u);

        constexpr std::uint8_t ident[16]{0x7F, 'E', 'L', 'F', 2, 1, 1, 0};
        out.push_bytes(ident, 16);
        out.push_u16(1);
        out.push_u16(elf_em_x86_64);
        out.push_u32(1);
        out.push_u64(0);
        out.push_u64(0);
        out.push_u64(cursor);
        out.push_u32(0);
        out.push_u16(64);
        out.push_u16(0);
        out.push_u16(0);
        out.push_u16(64);
        out.push_u16(S_COUNT);
        out.push_u16(S_SHSTRTAB);

        for (std::size_t i = 1; i < S_COUNT; ++i)
        {
            if (sections[i].type == 8u)
            {
                continue;
            }
            out.push_zeros(
                static_cast<std::size_t>(sections[i].offset - out.size())
            );
            out.push_bytes(sections[i].data.view());
        }
        out.push_zeros(static_cast<std::size_t>(cursor - out.size()));
        out.push_zeros(64);

        for (std::size_t i = 1; i < S_COUNT; ++i)
        {
            auto const& s = sections[i];
            out.push_u32(s.name_offset);
            out.push_u32(s.type);
            out.push_u64(s.flags);
            out.push_u64(0);
            out.push_u64(s.offset);
            out.push_u64(s.type == 8u ? s.size_override : s.data.size());
            out.push_u32(s.link);
            out.push_u32(s.info);
            out.push_u64(s.align == 0 ? 1ull : s.align);
            out.push_u64(s.entsize);
        }
        return true;
    }

}  // namespace light::codegen
