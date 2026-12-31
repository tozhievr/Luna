export module light.cg.mc;

import std;
export import light.cg.ir;

export namespace light::codegen
{
    enum class SectionId : std::uint8_t
    {
        Text,
        Data,
        RoData,
        Bss,
        Tls,
        Count,
    };

    inline constexpr std::uint8_t section_undefined = 0xFFu;
    inline constexpr std::size_t  mc_section_count =
        static_cast<std::size_t>(SectionId::Count);

    enum class RelocKind : std::uint8_t
    {
        Abs64,
        Pc32,
        Plt32,
        SecRel,
    };

    struct MCSymbol
    {
        std::uint32_t name        = invalid_id;
        std::uint8_t  section     = section_undefined;
        Binding       binding     = Binding::Global;
        bool          is_function = false;
        std::uint32_t offset      = 0;
        std::uint32_t size        = 0;
    };

    struct MCReloc
    {
        std::uint8_t  section = 0;
        RelocKind     kind    = RelocKind::Abs64;
        std::uint32_t offset  = 0;
        std::uint32_t symbol  = invalid_id;
        std::int64_t  addend  = 0;
    };

    struct MCModule
    {
        StringInterner                           names;
        std::vector<MCSymbol>                    symbols;
        std::array<ByteBuffer, mc_section_count> sections;
        std::array<std::uint32_t, mc_section_count>
                                     alignment{16u, 1u, 1u, 1u, 1u};
        std::uint32_t                bss_size = 0;
        std::vector<MCReloc>         relocs;
        std::uint32_t                constant_counter = 0;
        std::array<std::uint8_t, 22> npabi_info{};
        bool                         has_npabi_info = false;

        [[nodiscard]] std::string_view symbol_name(
            std::uint32_t symbol
        ) const noexcept
        {
            return names.get(symbols[symbol].name);
        }

        [[nodiscard]] char const* symbol_c_str(
            std::uint32_t symbol
        ) const noexcept
        {
            return names.c_str(symbols[symbol].name);
        }

        [[nodiscard]] std::uint32_t add_symbol(
            std::string_view name,
            Binding          binding = Binding::Global
        )
        {
            MCSymbol sym{};
            sym.name      = names.intern(name);
            sym.section   = section_undefined;
            sym.binding   = binding;
            auto const id = static_cast<std::uint32_t>(symbols.size());
            symbols.push_back(sym);
            return id;
        }

        void define_symbol(
            std::uint32_t symbol,
            SectionId     section,
            std::uint32_t offset,
            std::uint32_t size,
            bool          is_function
        ) noexcept
        {
            MCSymbol& entry   = symbols[symbol];
            entry.section     = static_cast<std::uint8_t>(section);
            entry.offset      = offset;
            entry.size        = size;
            entry.is_function = is_function;
        }

        void add_reloc(
            SectionId     section,
            std::uint32_t offset,
            std::uint32_t symbol,
            RelocKind     kind,
            std::int64_t  addend = 0
        )
        {
            relocs.push_back(
                MCReloc{
                    static_cast<std::uint8_t>(section),
                    kind,
                    offset,
                    symbol,
                    addend
                }
            );
        }

        [[nodiscard]] std::uint32_t align_section(
            SectionId     section,
            std::uint32_t align
        )
        {
            auto const idx = static_cast<std::size_t>(section);
            if (align > alignment[idx])
            {
                alignment[idx] = align;
            }
            if (section == SectionId::Bss)
            {
                bss_size = align_up_u32(bss_size, align);
                return bss_size;
            }
            sections[idx].align(align);
            return static_cast<std::uint32_t>(sections[idx].size());
        }

        [[nodiscard]] std::uint32_t add_constant(
            void const*   bytes,
            std::uint32_t size,
            std::uint32_t align
        )
        {
            std::string const   name = std::format(".LC{}", constant_counter++);
            std::uint32_t const sym  = add_symbol(name, Binding::Local);
            std::uint32_t const offset =
                align_section(SectionId::RoData, align);
            sections[static_cast<std::size_t>(SectionId::RoData)].push_bytes(
                bytes,
                size
            );
            define_symbol(sym, SectionId::RoData, offset, size, false);
            return sym;
        }

        bool import_module(Module const& module)
        {
            symbols.reserve(symbols.size() + module.symbols.size());
            for (SymbolId sym = 0; sym < module.symbols.size(); ++sym)
            {
                auto const&         info = module.symbols[sym];
                std::uint32_t const id =
                    add_symbol(module.symbol_name(sym), info.binding);
                if (id != sym)
                {
                    return false;
                }
                symbols[id].is_function = (info.kind == SymKind::Func);
            }
            for (SymbolId sym = 0; sym < module.symbols.size(); ++sym)
            {
                auto const& info = module.symbols[sym];
                if (info.kind != SymKind::Data || !info.defined)
                {
                    continue;
                }
                SectionId const sec =
                    (info.section == DataSec::RW)   ? SectionId::Data
                    : (info.section == DataSec::RO) ? SectionId::RoData
                                                    : SectionId::Bss;
                std::uint32_t const offset = align_section(sec, info.align);
                if (sec == SectionId::Bss)
                {
                    bss_size += info.size;
                }
                else
                {
                    sections[static_cast<std::size_t>(sec)].push_bytes(
                        module.data.data() + info.data_offset,
                        info.size
                    );
                }
                define_symbol(sym, sec, offset, info.size, false);
            }
            for (auto const& reloc : module.relocs)
            {
                MCSymbol const& owner = symbols[reloc.owner];
                if (owner.section == section_undefined
                    || owner.section
                           == static_cast<std::uint8_t>(SectionId::Bss))
                {
                    return false;
                }
                add_reloc(
                    static_cast<SectionId>(owner.section),
                    owner.offset + reloc.offset,
                    reloc.target,
                    reloc.pc32 ? RelocKind::Pc32 : RelocKind::Abs64,
                    reloc.addend
                );
            }
            return true;
        }
    };

}  // namespace light::codegen
