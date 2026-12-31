export module light.cg.obj.read;

import std;
export import light.cg.obj;
import light.npabi;

export namespace light::codegen
{
    struct ObjArchive
    {
        std::vector<std::unique_ptr<MCModule>> members;
        std::vector<std::string>               dlls;
        std::vector<std::string>               import_names;
        std::vector<std::uint32_t>             import_dll;
    };

    namespace detail
    {
        [[nodiscard]] inline std::uint16_t get16(std::uint8_t const* p) noexcept
        {
            return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
        }

        [[nodiscard]] inline std::uint32_t get32(std::uint8_t const* p) noexcept
        {
            return static_cast<std::uint32_t>(p[0])
                   | (static_cast<std::uint32_t>(p[1]) << 8)
                   | (static_cast<std::uint32_t>(p[2]) << 16)
                   | (static_cast<std::uint32_t>(p[3]) << 24);
        }

        [[nodiscard]] inline std::uint64_t get64(std::uint8_t const* p) noexcept
        {
            return static_cast<std::uint64_t>(get32(p))
                   | (static_cast<std::uint64_t>(get32(p + 4)) << 32);
        }

        [[nodiscard]] inline bool dropped_section(
            std::string_view name,
            std::uint32_t    flags
        ) noexcept
        {
            constexpr std::uint32_t scn_lnk_info        = 0x00000200u;
            constexpr std::uint32_t scn_lnk_remove      = 0x00000800u;
            constexpr std::uint32_t scn_mem_discardable = 0x02000000u;
            constexpr std::array<std::string_view, 11> prefixes{
                ".debug",
                ".pdata",
                ".xdata",
                ".drectve",
                ".llvm",
                ".gfids",
                ".giats",
                ".gljmp",
                ".sxdata",
                ".rsrc",
                ".idata"
            };
            if ((flags & (scn_lnk_remove | scn_lnk_info | scn_mem_discardable))
                != 0)
            {
                return true;
            }
            for (std::string_view p : prefixes)
            {
                if (name.starts_with(p))
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] inline bool exported_sym(MCSymbol const& s) noexcept
        {
            return s.section != section_undefined
                   && s.binding != Binding::Local;
        }
    }  // namespace detail

    [[nodiscard]] inline std::unique_ptr<MCModule> read_coff(
        std::span<std::uint8_t const> bytes,
        std::string_view              what,
        Diag*                         diag = nullptr
    )
    {
        constexpr std::uint32_t scn_cnt_code   = 0x00000020u;
        constexpr std::uint32_t scn_cnt_uninit = 0x00000080u;
        constexpr std::uint32_t scn_lnk_comdat = 0x00001000u;
        constexpr std::uint32_t scn_mem_write  = 0x80000000u;
        constexpr std::uint8_t  skipped        = 0xFFu;

        std::uint8_t const* const d = bytes.data();
        std::size_t const         n = bytes.size();
        if (n < 20 || detail::get16(d) != 0x8664u)
        {
            diag_emit(
                diag,
                DiagCode::LinkerInvalidObjectFile,
                std::format("{}: not an AMD64 COFF object", what),
                what
            );
            return nullptr;
        }
        std::uint32_t const section_count = detail::get16(d + 2);
        std::uint32_t const symtab        = detail::get32(d + 8);
        std::uint32_t const symbol_count  = detail::get32(d + 12);
        std::uint32_t const optional      = detail::get16(d + 16);
        if (symtab == 0
            || static_cast<std::uint64_t>(symtab)
                       + static_cast<std::uint64_t>(symbol_count) * 18u + 4u
                   > n
            || 20u + optional + static_cast<std::uint64_t>(section_count) * 40u
                   > n)
        {
            diag_error_code(
                diag,
                DiagCode::LinkerInvalidObjectFile,
                "{}: truncated COFF object",
                what
            );
            return nullptr;
        }
        std::uint32_t const string_table = symtab + symbol_count * 18u;

        auto coff_sym_name =
            [&](std::uint8_t const* entry,
                char (&small)[9]) -> std::optional<std::string_view>
        {
            if (detail::get32(entry) == 0)
            {
                std::uint32_t const off = detail::get32(entry + 4);
                if (static_cast<std::size_t>(string_table) + off >= n)
                {
                    return std::nullopt;
                }
                char const* ptr =
                    reinterpret_cast<char const*>(d + string_table + off);
                return std::string_view(ptr);
            }
            std::memcpy(small, entry, 8);
            small[8] = '\0';
            return std::string_view(small);
        };

        auto                       mc = std::make_unique<MCModule>();
        std::vector<std::uint8_t>  target(section_count, skipped);
        std::vector<std::uint8_t>  comdat(section_count, 0u);
        std::vector<std::uint32_t> base(section_count, 0u);
        std::vector<std::uint32_t> symmap(symbol_count, invalid_id);

        struct WeakAlias
        {
            std::uint32_t symbol = 0;
            std::uint32_t tag    = invalid_id;
        };

        std::vector<WeakAlias> weaks;

        for (std::uint32_t i = 0; i < section_count; ++i)
        {
            std::uint8_t const* const h =
                d + 20u + optional + static_cast<std::size_t>(i) * 40u;
            char small[9]{};
            std::memcpy(small, h, 8);
            std::string_view name(small);
            if (small[0] == '/')
            {
                std::uint32_t off = 0;
                std::from_chars(small + 1, small + 8, off);
                if (static_cast<std::size_t>(string_table) + off < n)
                {
                    name =
                        reinterpret_cast<char const*>(d + string_table + off);
                }
            }
            std::uint32_t const flags   = detail::get32(h + 36);
            std::uint32_t const raw     = detail::get32(h + 16);
            std::uint32_t const pointer = detail::get32(h + 20);
            std::uint32_t const shift   = (flags >> 20) & 0xFu;
            std::uint32_t const alignment =
                (shift != 0) ? (1u << (shift - 1u)) : 16u;
            if (name == ".npabi.info")
            {
                if (pointer == 0
                    || static_cast<std::uint64_t>(pointer) + raw > n
                    || !light::npabi::InfoCompatible(
                        bytes.subspan(pointer, raw),
                        light::npabi::MakeInfo(light::npabi::Profile::WinX64)
                    ))
                {
                    diag_error_code(
                        diag,
                        DiagCode::LinkerIncompatibleObjectFile,
                        "{}: {}: incompatible or malformed .npabi.info",
                        what,
                        light::npabi::DiagCode(
                            light::npabi::Diag::FingerprintMismatch
                        )
                    );
                    return nullptr;
                }
                target[i] = skipped;
                continue;
            }
            if (detail::dropped_section(name, flags))
            {
                target[i] = skipped;
                continue;
            }
            SectionId id = SectionId::RoData;
            if (name.starts_with(".tls"))
            {
                id = SectionId::Tls;
            }
            else if ((flags & scn_cnt_uninit) != 0)
            {
                id = SectionId::Bss;
            }
            else if ((flags & scn_cnt_code) != 0)
            {
                id = SectionId::Text;
            }
            else if ((flags & scn_mem_write) != 0)
            {
                id = SectionId::Data;
            }
            target[i]      = static_cast<std::uint8_t>(id);
            comdat[i]      = (flags & scn_lnk_comdat) != 0 ? 1u : 0u;
            auto const idx = static_cast<std::size_t>(id);
            if (alignment > mc->alignment[idx])
            {
                mc->alignment[idx] = alignment;
            }
            if (id == SectionId::Bss)
            {
                mc->bss_size = align_up_u32(mc->bss_size, alignment);
                base[i]      = mc->bss_size;
                mc->bss_size += raw;
            }
            else
            {
                base[i] = mc->align_section(id, alignment);
                if (raw != 0)
                {
                    if (pointer == 0
                        || static_cast<std::uint64_t>(pointer) + raw > n)
                    {
                        diag_error_code(
                            diag,
                            DiagCode::LinkerInvalidObjectFile,
                            "{}: section '{}' is outside the file",
                            what,
                            name
                        );
                        return nullptr;
                    }
                    mc->sections[idx].push_bytes(d + pointer, raw);
                }
            }
        }

        for (std::uint32_t i = 0; i < symbol_count;)
        {
            std::uint8_t const* const s =
                d + symtab + static_cast<std::size_t>(i) * 18u;
            std::uint32_t const aux     = s[17];
            std::uint8_t const  storage = s[16];
            auto const          section =
                static_cast<std::int16_t>(detail::get16(s + 12));
            std::uint32_t const value       = detail::get32(s + 8);
            bool const          is_function = (detail::get16(s + 14) >> 4) == 2;
            char                small[9]{};
            auto                name_opt = coff_sym_name(s, small);
            if (!name_opt)
            {
                diag_error_code(
                    diag,
                    DiagCode::LinkerInvalidObjectFile,
                    "{}: bad symbol name",
                    what
                );
                return nullptr;
            }
            std::uint32_t id = invalid_id;
            if (storage == 105u)
            {
                weaks.push_back(
                    WeakAlias{i, aux > 0 ? detail::get32(s + 18) : invalid_id}
                );
            }
            else if (
                (storage == 2u || storage == 3u || storage == 6u) && section > 0
            )
            {
                if (section <= static_cast<std::int32_t>(section_count)
                    && target[section - 1] != skipped)
                {
                    Binding const binding = (storage != 2u) ? Binding::Local
                                            : comdat[section - 1]
                                                ? Binding::Weak
                                                : Binding::Global;
                    id                    = mc->add_symbol(*name_opt, binding);
                    mc->define_symbol(
                        id,
                        static_cast<SectionId>(target[section - 1]),
                        base[section - 1] + value,
                        0,
                        is_function
                    );
                }
            }
            else if (storage == 2u && section == 0)
            {
                if (value == 0)
                {
                    id = mc->add_symbol(*name_opt, Binding::Global);
                }
                else
                {
                    std::uint32_t const al = value >= 16u  ? 16u
                                             : value >= 8u ? 8u
                                             : value >= 4u ? 4u
                                                           : 1u;
                    id           = mc->add_symbol(*name_opt, Binding::Weak);
                    mc->bss_size = align_up_u32(mc->bss_size, al);
                    mc->define_symbol(
                        id,
                        SectionId::Bss,
                        mc->bss_size,
                        value,
                        false
                    );
                    mc->bss_size += value;
                    if (al > mc->alignment
                                 [static_cast<std::size_t>(SectionId::Bss)])
                    {
                        mc->alignment[static_cast<std::size_t>(
                            SectionId::Bss
                        )] = al;
                    }
                }
            }
            symmap[i] = id;
            i += 1u + aux;
        }

        for (auto const& w : weaks)
        {
            std::uint8_t const* const s =
                d + symtab + static_cast<std::size_t>(w.symbol) * 18u;
            char                small[9]{};
            auto                name_opt = coff_sym_name(s, small);
            std::uint32_t const id =
                name_opt ? mc->add_symbol(*name_opt, Binding::Weak)
                         : invalid_id;
            std::uint32_t const tag =
                (w.tag < symbol_count) ? symmap[w.tag] : invalid_id;
            if (id != invalid_id && tag != invalid_id
                && mc->symbols[tag].section != section_undefined)
            {
                MCSymbol const& to = mc->symbols[tag];
                mc->define_symbol(
                    id,
                    static_cast<SectionId>(to.section),
                    to.offset,
                    to.size,
                    to.is_function
                );
            }
            symmap[w.symbol] = id;
        }

        for (std::uint32_t i = 0; i < section_count; ++i)
        {
            std::uint8_t const* const h =
                d + 20u + optional + static_cast<std::size_t>(i) * 40u;
            std::uint32_t const count   = detail::get16(h + 32);
            std::uint32_t const pointer = detail::get32(h + 24);
            if (target[i] == skipped || count == 0)
            {
                continue;
            }
            if (static_cast<std::uint64_t>(pointer)
                    + static_cast<std::uint64_t>(count) * 10u
                > n)
            {
                diag_error_code(
                    diag,
                    DiagCode::LinkerInvalidObjectFile,
                    "{}: relocations are outside the file",
                    what
                );
                return nullptr;
            }
            for (std::uint32_t k = 0; k < count; ++k)
            {
                std::uint8_t const* const r =
                    d + pointer + static_cast<std::size_t>(k) * 10u;
                std::uint32_t const where     = detail::get32(r);
                std::uint32_t const sym_index = detail::get32(r + 4);
                std::uint16_t const type      = detail::get16(r + 8);
                if (type == 0)
                {
                    continue;
                }
                std::uint32_t const sym =
                    (sym_index < symbol_count) ? symmap[sym_index] : invalid_id;
                std::uint32_t const offset = base[i] + where;
                if (target[i] == static_cast<std::uint8_t>(SectionId::Bss)
                    || offset + 4u > mc->sections[target[i]].size())
                {
                    diag_error_code(
                        diag,
                        DiagCode::LinkerInvalidObjectFile,
                        "{}: relocation outside its section",
                        what
                    );
                    return nullptr;
                }
                if (sym == invalid_id)
                {
                    diag_error_code(
                        diag,
                        DiagCode::LinkerUnresolvedRelocation,
                        "{}: relocation against a dropped symbol",
                        what
                    );
                    return nullptr;
                }
                std::uint8_t const* const field =
                    mc->sections[target[i]].data() + offset;
                RelocKind    kind   = RelocKind::Abs64;
                std::int64_t addend = 0;
                if (type == 1u)
                {
                    kind   = RelocKind::Abs64;
                    addend = static_cast<std::int64_t>(detail::get64(field));
                }
                else if (type >= 4u && type <= 9u)
                {
                    kind   = RelocKind::Pc32;
                    addend = static_cast<std::int64_t>(
                                 static_cast<std::int32_t>(detail::get32(field))
                             )
                             - 4 - static_cast<std::int64_t>(type - 4u);
                }
                else if (type == 0xBu)
                {
                    kind   = RelocKind::SecRel;
                    addend = static_cast<std::int64_t>(
                        static_cast<std::int32_t>(detail::get32(field))
                    );
                }
                else
                {
                    diag_error_code(
                        diag,
                        DiagCode::LinkerUnsupportedRelocation,
                        "{}: unsupported relocation type {}",
                        what,
                        static_cast<unsigned>(type)
                    );
                    return nullptr;
                }
                mc->add_reloc(
                    static_cast<SectionId>(target[i]),
                    offset,
                    sym,
                    kind,
                    addend
                );
            }
        }
        return mc;
    }

    inline bool archive_load(
        std::span<std::uint8_t const> bytes,
        std::string_view              what,
        ObjArchive&                   out,
        Diag*                         diag = nullptr
    )
    {
        out = ObjArchive{};
        if (bytes.size() < 8 || std::memcmp(bytes.data(), "!<arch>\n", 8) != 0)
        {
            auto mc = read_coff(bytes, what, diag);
            if (!mc)
            {
                return false;
            }
            out.members.push_back(std::move(mc));
            return true;
        }

        auto add_dll = [&](std::string_view name) -> std::uint32_t
        {
            for (std::size_t i = 0; i < out.dlls.size(); ++i)
            {
                if (out.dlls[i] == name)
                {
                    return static_cast<std::uint32_t>(i);
                }
            }
            out.dlls.emplace_back(name);
            return static_cast<std::uint32_t>(out.dlls.size() - 1u);
        };

        std::size_t pos = 8;
        while (pos + 60 <= bytes.size())
        {
            std::uint8_t const* const h = bytes.data() + pos;
            char                      digits[11]{};
            std::memcpy(digits, h + 48, 10);
            std::size_t length = 0;
            std::from_chars(digits, digits + 10, length);
            std::uint8_t const* const body = h + 60;
            if (pos + 60 + length > bytes.size())
            {
                diag_error_code(
                    diag,
                    DiagCode::LinkerInvalidObjectFile,
                    "{}: truncated archive member",
                    what
                );
                out = ObjArchive{};
                return false;
            }
            bool const special = (h[0] == '/' && (h[1] == ' ' || h[1] == '/'));
            if (!special && length >= 20 && detail::get16(body) == 0
                && detail::get16(body + 2) == 0xFFFFu)
            {
                char const* const text =
                    reinterpret_cast<char const*>(body + 20);
                std::size_t const limit   = length - 20;
                std::size_t       sym_len = 0;
                while (sym_len < limit && text[sym_len] != '\0')
                {
                    ++sym_len;
                }
                if (sym_len + 1 < limit)
                {
                    std::uint32_t const dll =
                        add_dll(std::string_view(text + sym_len + 1));
                    out.import_names.emplace_back(text, sym_len);
                    out.import_dll.push_back(dll);
                }
            }
            else if (!special && length >= 20 && detail::get16(body) == 0x8664u)
            {
                auto mc = read_coff({body, length}, what, diag);
                if (!mc)
                {
                    out = ObjArchive{};
                    return false;
                }
                out.members.push_back(std::move(mc));
            }
            pos += 60 + length + (length & 1u);
        }
        return true;
    }

    inline bool archives_select(
        std::span<MCModule const* const> base,
        std::span<ObjArchive const>      archives,
        std::string_view                 entry,
        std::vector<MCModule const*>&    selected
    )
    {
        StringInterner               names;
        std::vector<MCModule const*> all;
        for (auto const& a : archives)
        {
            for (auto const& m : a.members)
            {
                all.push_back(m.get());
            }
        }
        for (MCModule const* mc : base)
        {
            for (std::size_t s = 0; s < mc->symbols.size(); ++s)
            {
                if (mc->symbols[s].section == section_undefined
                    || detail::exported_sym(mc->symbols[s]))
                {
                    (void)names.intern(
                        mc->symbol_name(static_cast<std::uint32_t>(s))
                    );
                }
            }
        }
        for (MCModule const* mc : all)
        {
            for (std::size_t s = 0; s < mc->symbols.size(); ++s)
            {
                if (mc->symbols[s].section == section_undefined
                    || detail::exported_sym(mc->symbols[s]))
                {
                    (void)names.intern(
                        mc->symbol_name(static_cast<std::uint32_t>(s))
                    );
                }
            }
        }
        std::uint32_t const entry_id =
            entry.empty() ? invalid_id : names.intern(entry);

        std::vector<std::uint32_t> provider(names.count(), invalid_id);
        std::vector<std::uint8_t>  defined(names.count(), 0u);
        std::vector<std::uint8_t>  taken(all.size(), 0u);

        for (std::size_t m = 0; m < all.size(); ++m)
        {
            for (std::size_t s = 0; s < all[m]->symbols.size(); ++s)
            {
                if (detail::exported_sym(all[m]->symbols[s]))
                {
                    std::uint32_t const id = names.intern(
                        all[m]->symbol_name(static_cast<std::uint32_t>(s))
                    );
                    if (provider[id] == invalid_id)
                    {
                        provider[id] = static_cast<std::uint32_t>(m);
                    }
                }
            }
        }

        std::vector<MCModule const*> queue;
        queue.reserve(base.size() + all.size());
        for (MCModule const* mc : base)
        {
            queue.push_back(mc);
            for (std::size_t s = 0; s < mc->symbols.size(); ++s)
            {
                if (detail::exported_sym(mc->symbols[s]))
                {
                    defined[names.intern(
                        mc->symbol_name(static_cast<std::uint32_t>(s))
                    )] = 1;
                }
            }
        }

        auto take = [&](std::uint32_t member_index)
        {
            MCModule const* chosen = all[member_index];
            taken[member_index]    = 1;
            queue.push_back(chosen);
            selected.push_back(chosen);
            for (std::size_t s = 0; s < chosen->symbols.size(); ++s)
            {
                if (detail::exported_sym(chosen->symbols[s]))
                {
                    defined[names.intern(
                        chosen->symbol_name(static_cast<std::uint32_t>(s))
                    )] = 1;
                }
            }
        };

        if (entry_id != invalid_id && !defined[entry_id]
            && provider[entry_id] != invalid_id)
        {
            take(provider[entry_id]);
        }
        for (std::size_t head = 0; head < queue.size(); ++head)
        {
            MCModule const* mc = queue[head];
            for (std::size_t s = 0; s < mc->symbols.size(); ++s)
            {
                if (mc->symbols[s].section != section_undefined)
                {
                    continue;
                }
                std::uint32_t const id =
                    names.find(mc->symbol_name(static_cast<std::uint32_t>(s)));
                if (id != invalid_id && !defined[id]
                    && provider[id] != invalid_id && !taken[provider[id]])
                {
                    take(provider[id]);
                }
            }
        }
        return true;
    }

}  // namespace light::codegen
