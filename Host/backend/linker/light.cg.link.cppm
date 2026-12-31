export module light.cg.link;

import std;
export import light.cg.obj;

export namespace light::codegen
{
    enum class LinkFormat : std::uint8_t
    {
        PE,
        Flat,
    };

    struct LinkOptions
    {
        LinkFormat                        format           = LinkFormat::PE;
        std::string_view                  entry            = {};
        std::uint64_t                     image_base       = 0;
        bool                              gui_subsystem    = false;
        bool                              flat_include_bss = false;
        std::uint32_t                     stack_reserve    = 0;
        std::span<std::string_view const> dlls             = {};
        std::string_view                  dll_directory    = {};
        std::span<std::string_view const> hint_names       = {};
        std::span<std::uint32_t const>    hint_dlls        = {};
    };

    namespace detail
    {
        inline constexpr std::uint32_t pe_section_align = 0x1000u;
        inline constexpr std::uint32_t pe_file_align    = 0x200u;
        inline constexpr std::uint32_t pe_header_size   = 0x200u;
        inline constexpr std::uint32_t stub_size        = 8u;

        [[nodiscard]] inline bool is_kernel32(std::string_view name) noexcept
        {
            constexpr std::string_view system_name = "kernel32.dll";
            return std::ranges::equal(
                name,
                system_name,
                [](char a, char b)
                {
                    return (a >= 'A' && a <= 'Z' ? a + ('a' - 'A') : a) == b;
                }
            );
        }

        [[nodiscard]] inline std::uint16_t rd16(std::uint8_t const* p) noexcept
        {
            return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
        }

        [[nodiscard]] inline std::uint32_t rd32(std::uint8_t const* p) noexcept
        {
            return static_cast<std::uint32_t>(p[0])
                   | (static_cast<std::uint32_t>(p[1]) << 8)
                   | (static_cast<std::uint32_t>(p[2]) << 16)
                   | (static_cast<std::uint32_t>(p[3]) << 24);
        }

        inline void put32(std::uint8_t* where, std::uint32_t v) noexcept
        {
            std::memcpy(where, &v, 4);
        }

        inline void out_pad_to(ByteBuffer& out, std::size_t size)
        {
            if (out.size() < size)
            {
                out.push_zeros(size - out.size());
            }
        }

        [[nodiscard]] inline std::vector<std::uint8_t> read_binary_file(
            std::filesystem::path const& path
        )
        {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file)
            {
                return {};
            }
            auto const pos = file.tellg();
            if (pos <= 0)
            {
                return {};
            }
            std::vector<std::uint8_t> data(static_cast<std::size_t>(pos));
            file.seekg(0, std::ios::beg);
            if (!file.read(
                    reinterpret_cast<char*>(data.data()),
                    static_cast<std::streamsize>(data.size())
                ))
            {
                return {};
            }
            return data;
        }

        [[nodiscard]] inline std::uint32_t pe_rva_to_offset(
            std::span<std::uint8_t const> image,
            std::uint32_t                 rva
        ) noexcept
        {
            std::uint8_t const* const d        = image.data();
            std::uint32_t const       pe       = rd32(d + 0x3C);
            std::uint32_t const       sections = rd16(d + pe + 6);
            std::uint32_t const       optional = rd16(d + pe + 20);
            std::uint8_t const* const table    = d + pe + 24 + optional;
            for (std::uint32_t i = 0; i < sections; ++i)
            {
                std::uint8_t const* const s = table + i * 40u;
                if (static_cast<std::size_t>(s - d) + 40u > image.size())
                {
                    break;
                }
                std::uint32_t const va   = rd32(s + 12);
                std::uint32_t const span = std::max(rd32(s + 8), rd32(s + 16));
                if (rva >= va && rva < va + span)
                {
                    return rd32(s + 20) + (rva - va);
                }
            }
            return invalid_id;
        }

        struct ExportList
        {
            std::vector<std::uint8_t> image;
            std::uint32_t             count        = 0;
            std::uint32_t             names_offset = invalid_id;

            bool open(std::string_view directory, std::string_view dll)
            {
                std::filesystem::path p;
                if (!dll.empty()
                    && (dll[0] == '/' || dll[0] == '\\'
                        || (dll.size() >= 2 && dll[1] == ':')))
                {
                    p = dll;
                }
                else
                {
                    p = std::filesystem::path(directory) / dll;
                }
                image = read_binary_file(p);
                if (image.size() < 0x200 || image[0] != 'M')
                {
                    image.clear();
                    return false;
                }
                std::uint32_t const pe = rd32(image.data() + 0x3C);
                if (pe + 24u + 112u + 8u > image.size()
                    || rd16(image.data() + pe + 24) != 0x20Bu)
                {
                    image.clear();
                    return false;
                }
                std::uint32_t const rva = rd32(image.data() + pe + 24 + 112);
                std::uint32_t const off =
                    (rva != 0) ? pe_rva_to_offset(image, rva) : invalid_id;
                if (off == invalid_id || off + 40u > image.size())
                {
                    image.clear();
                    return false;
                }
                std::uint8_t const* const dir = image.data() + off;
                count                         = rd32(dir + 24);
                names_offset = pe_rva_to_offset(image, rd32(dir + 32));
                if (names_offset == invalid_id)
                {
                    image.clear();
                    return false;
                }
                return true;
            }

            [[nodiscard]] bool has(std::string_view name) const noexcept
            {
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    if (names_offset + static_cast<std::size_t>(i) * 4u + 4u
                        > image.size())
                    {
                        return false;
                    }
                    std::uint32_t const nrva =
                        rd32(image.data() + names_offset + i * 4u);
                    std::uint32_t const noff = pe_rva_to_offset(image, nrva);
                    if (noff != invalid_id && noff < image.size())
                    {
                        char const* s =
                            reinterpret_cast<char const*>(image.data() + noff);
                        if (std::string_view(s) == name)
                        {
                            return true;
                        }
                    }
                }
                return false;
            }
        };

        struct LDef
        {
            std::uint32_t module = 0;
            std::uint32_t symbol = 0;
            bool          weak   = false;
            bool          valid  = false;
        };

        struct ImportFn
        {
            std::uint32_t name = invalid_id;
            std::uint32_t dll  = invalid_id;
            std::uint32_t stub = 0;
            std::uint32_t iat  = 0;
        };

        struct Linker
        {
            std::span<MCModule const* const> modules;
            LinkOptions const&               options;
            Diag*                            diag = nullptr;
            StringInterner                   names;
            std::vector<LDef>                defs;
            std::vector<std::array<std::uint32_t, mc_section_count>>
                                                        module_offset;
            std::array<std::uint32_t, mc_section_count> merged_size{};
            std::array<std::uint32_t, mc_section_count>
                merged_align{1u, 1u, 1u, 1u, 1u};
            std::array<ByteBuffer, mc_section_count>    merged;
            std::array<std::uint64_t, mc_section_count> rva{};
            std::vector<ImportFn>                       imports;
            std::vector<std::uint32_t>                  import_of;
            std::uint32_t                               stub_area       = 0;
            std::uint32_t                               start_stub      = 0;
            std::uint32_t                               start_stub_size = 0;
            std::uint32_t                               flat_header     = 0;
            std::uint32_t                               import_blob_rva = 0;

            [[nodiscard]] std::uint32_t name_id(
                MCModule const& mc,
                std::uint32_t   sym
            )
            {
                return names.intern(mc.symbol_name(sym));
            }

            void merge_sections()
            {
                module_offset.resize(modules.size());
                for (std::size_t m = 0; m < modules.size(); ++m)
                {
                    MCModule const& mc = *modules[m];
                    for (std::size_t id = 0; id < mc_section_count; ++id)
                    {
                        std::uint32_t const al =
                            mc.alignment[id] != 0 ? mc.alignment[id] : 1u;
                        std::uint32_t const sz =
                            (id == static_cast<std::size_t>(SectionId::Bss))
                                ? mc.bss_size
                                : static_cast<std::uint32_t>(
                                      mc.sections[id].size()
                                  );
                        std::uint32_t const off =
                            align_up_u32(merged_size[id], al);
                        if (al > merged_align[id])
                        {
                            merged_align[id] = al;
                        }
                        module_offset[m][id] = off;
                        if (id != static_cast<std::size_t>(SectionId::Bss))
                        {
                            merged[id].push_zeros(off - merged[id].size());
                            merged[id].push_bytes(mc.sections[id].view());
                        }
                        merged_size[id] = off + sz;
                    }
                }
            }

            bool collect_definitions()
            {
                for (std::size_t m = 0; m < modules.size(); ++m)
                {
                    MCModule const& mc = *modules[m];
                    for (std::uint32_t s = 0; s < mc.symbols.size(); ++s)
                    {
                        MCSymbol const& sym = mc.symbols[s];
                        if (sym.section == section_undefined
                            || sym.binding == Binding::Local)
                        {
                            continue;
                        }
                        std::uint32_t const id = name_id(mc, s);
                        if (defs.size() <= id)
                        {
                            defs.resize(id + 1u);
                        }
                        LDef& def = defs[id];
                        if (def.valid && !def.weak
                            && sym.binding != Binding::Weak)
                        {
                            diag_emit(
                                diag,
                                DiagCode::LinkerDuplicateSymbol,
                                std::format(
                                    "link: duplicate definition of '{}'",
                                    mc.symbol_name(s)
                                ),
                                mc.symbol_name(s)
                            );
                            return false;
                        }
                        if (!def.valid
                            || (def.weak && sym.binding != Binding::Weak))
                        {
                            def = LDef{
                                static_cast<std::uint32_t>(m),
                                s,
                                sym.binding == Binding::Weak,
                                true
                            };
                        }
                    }
                }
                return true;
            }

            [[nodiscard]] bool resolve(
                std::uint32_t  m,
                std::uint32_t  s,
                std::uint32_t& dm,
                std::uint32_t& ds
            )
            {
                MCModule const& mc  = *modules[m];
                MCSymbol const& sym = mc.symbols[s];
                if (sym.section != section_undefined)
                {
                    dm = m;
                    ds = s;
                    return true;
                }
                std::uint32_t const id = name_id(mc, s);
                if (id < defs.size() && defs[id].valid)
                {
                    dm = defs[id].module;
                    ds = defs[id].symbol;
                    return true;
                }
                return false;
            }

            [[nodiscard]] MCSymbol const& def_symbol(
                std::uint32_t m,
                std::uint32_t s
            ) const noexcept
            {
                return modules[m]->symbols[s];
            }

            [[nodiscard]] std::uint64_t symbol_rva(
                std::uint32_t m,
                std::uint32_t s
            ) const noexcept
            {
                MCSymbol const& sym = def_symbol(m, s);
                if (sym.section == static_cast<std::uint8_t>(SectionId::Tls))
                {
                    std::string_view const nm = modules[m]->symbol_name(s);
                    if (nm == "_tls_start")
                    {
                        return rva[static_cast<std::size_t>(SectionId::Tls)];
                    }
                    if (nm == "_tls_end")
                    {
                        return rva[static_cast<std::size_t>(SectionId::Tls)]
                               + merged_size[static_cast<std::size_t>(
                                   SectionId::Tls
                               )];
                    }
                }
                return rva[sym.section] + module_offset[m][sym.section]
                       + sym.offset;
            }

            [[nodiscard]] std::uint32_t import_for(
                std::uint32_t id
            ) const noexcept
            {
                return (id < import_of.size()) ? import_of[id] : invalid_id;
            }

            bool collect_imports(bool want_exit_process)
            {
                std::string directory;
                if (!options.dll_directory.empty())
                {
                    directory = std::string(options.dll_directory);
                }
                else
                {
#if defined(__linux__)
                    // Cross-link against PE exports without executing DLLs.
                    auto root = std::getenv("LUNAC_WINDOWS_DLL_DIR");
                    directory = root ? root : "/usr/lib/wine/x86_64-windows";
#else
                    char const* root = std::getenv("SystemRoot");
                    directory        = std::format(
                        "{}\\System32",
                        root != nullptr ? root : "C:\\Windows"
                    );
#endif
                }
                std::vector<ExportList> lists(options.dlls.size());
                for (std::size_t i = 0; i < options.dlls.size(); ++i)
                {
                    (void)lists[i].open(directory, options.dlls[i]);
                }

                std::size_t cap = names.count() + 16u;
                for (MCModule const* mc : modules)
                {
                    cap += mc->symbols.size();
                }
                import_of.assign(cap, invalid_id);

                std::size_t const extra = want_exit_process ? 1u : 0u;
                for (std::size_t pass = 0; pass < modules.size() + extra;
                     ++pass)
                {
                    MCModule const* mc =
                        (pass < modules.size()) ? modules[pass] : nullptr;
                    std::size_t const sym_count =
                        mc != nullptr ? mc->symbols.size() : 1u;
                    for (std::size_t s = 0; s < sym_count; ++s)
                    {
                        std::string_view text =
                            mc != nullptr
                                ? mc->symbol_name(static_cast<std::uint32_t>(s))
                                : std::string_view("ExitProcess");
                        if (text.starts_with("__imp_"))
                        {
                            text.remove_prefix(6);
                        }
                        std::uint32_t dm = 0;
                        std::uint32_t ds = 0;
                        if (mc != nullptr)
                        {
                            if (mc->symbols[s].section != section_undefined
                                || resolve(
                                    static_cast<std::uint32_t>(pass),
                                    static_cast<std::uint32_t>(s),
                                    dm,
                                    ds
                                ))
                            {
                                continue;
                            }
                        }
                        std::uint32_t const id = names.intern(text);
                        if (mc != nullptr && id < defs.size() && defs[id].valid)
                        {
                            continue;
                        }
                        if (id >= import_of.size())
                        {
                            import_of.resize(id + 1u, invalid_id);
                        }
                        if (import_of[id] != invalid_id)
                        {
                            continue;
                        }
                        ImportFn fn{};
                        fn.dll = invalid_id;
                        for (std::size_t i = 0; i < options.hint_names.size();
                             ++i)
                        {
                            if (options.hint_names[i] == text)
                            {
                                fn.dll = options.hint_dlls[i];
                                break;
                            }
                        }
                        for (std::size_t i = 0;
                             fn.dll == invalid_id && i < options.dlls.size();
                             ++i)
                        {
                            if (!lists[i].image.empty() && lists[i].has(text))
                            {
                                fn.dll = static_cast<std::uint32_t>(i);
                                break;
                            }
                        }
                        // The synthetic PE startup calls the Windows API even
                        // when no local DLL exports can be inspected.
                        if (mc == nullptr && fn.dll == invalid_id)
                        {
                            auto dll =
                                std::ranges::find_if(options.dlls, is_kernel32);
                            if (dll != options.dlls.end())
                            {
                                fn.dll = static_cast<std::uint32_t>(
                                    dll - options.dlls.begin()
                                );
                            }
                        }
                        if (fn.dll == invalid_id)
                        {
                            continue;
                        }
                        fn.name = id;
                        import_of[id] =
                            static_cast<std::uint32_t>(imports.size());
                        imports.push_back(fn);
                    }
                }
                return true;
            }

            void build_imports(
                std::uint32_t  blob_rva,
                ByteBuffer&    blob,
                std::uint32_t& iat_start,
                std::uint32_t& iat_size,
                std::uint32_t& dir_size
            )
            {
                if (imports.empty())
                {
                    iat_start = iat_size = dir_size = 0;
                    return;
                }
                std::sort(
                    imports.begin(),
                    imports.end(),
                    [](ImportFn const& a, ImportFn const& b) noexcept
                    {
                        return (a.dll != b.dll) ? (a.dll < b.dll)
                                                : (a.name < b.name);
                    }
                );
                std::vector<std::uint8_t>  dll_used(options.dlls.size(), 0u);
                std::vector<std::uint32_t> dll_order;
                for (std::size_t i = 0; i < imports.size(); ++i)
                {
                    std::uint32_t const d      = imports[i].dll;
                    import_of[imports[i].name] = static_cast<std::uint32_t>(i);
                    if (d < dll_used.size() && !dll_used[d])
                    {
                        dll_used[d] = 1;
                        dll_order.push_back(d);
                    }
                }
                auto const used = static_cast<std::uint32_t>(dll_order.size());
                auto const desc_count = used + 1u;

                std::vector<std::uint32_t> ilt_start(used, 0u);
                std::vector<std::uint32_t> name_start(imports.size(), 0u);
                std::vector<std::uint32_t> dll_name(used, 0u);

                std::uint32_t cursor = desc_count * 20u;
                for (std::uint32_t k = 0; k < used; ++k)
                {
                    std::uint32_t n = 0;
                    for (auto const& imp : imports)
                    {
                        n += (imp.dll == dll_order[k]) ? 1u : 0u;
                    }
                    ilt_start[k] = cursor;
                    cursor += (n + 1u) * 16u;
                }
                for (std::size_t i = 0; i < imports.size(); ++i)
                {
                    std::string_view const text = names.get(imports[i].name);
                    name_start[i]               = cursor;
                    cursor += 2u + static_cast<std::uint32_t>(text.size()) + 1u;
                    cursor = align_up_u32(cursor, 2u);
                }
                for (std::uint32_t k = 0; k < used; ++k)
                {
                    dll_name[k] = cursor;
                    cursor += static_cast<std::uint32_t>(
                                  options.dlls[dll_order[k]].size()
                              )
                              + 1u;
                }
                blob.push_zeros(cursor);
                std::uint8_t* const b         = blob.data();
                std::uint32_t       first_iat = invalid_id;
                std::uint32_t       last_end  = 0;

                for (std::uint32_t k = 0; k < used; ++k)
                {
                    std::uint32_t n = 0;
                    for (auto const& imp : imports)
                    {
                        n += (imp.dll == dll_order[k]) ? 1u : 0u;
                    }
                    std::uint32_t const ilt = ilt_start[k];
                    std::uint32_t const iat = ilt + (n + 1u) * 8u;
                    std::uint32_t const v[5]{
                        blob_rva + ilt,
                        0,
                        0,
                        blob_rva + dll_name[k],
                        blob_rva + iat
                    };
                    std::memcpy(b + k * 20u, v, 20);
                    if (first_iat == invalid_id)
                    {
                        first_iat = iat;
                    }
                    last_end           = iat + (n + 1u) * 8u;
                    std::uint32_t slot = 0;
                    for (auto& imp : imports)
                    {
                        if (imp.dll != dll_order[k])
                        {
                            continue;
                        }
                        auto const idx =
                            static_cast<std::size_t>(&imp - imports.data());
                        std::uint64_t const entry = blob_rva + name_start[idx];
                        std::memcpy(b + ilt + slot * 8u, &entry, 8);
                        std::memcpy(b + iat + slot * 8u, &entry, 8);
                        imp.iat = iat + slot * 8u;
                        ++slot;
                    }
                }
                for (std::size_t i = 0; i < imports.size(); ++i)
                {
                    std::string_view const text = names.get(imports[i].name);
                    std::memcpy(
                        b + name_start[i] + 2u,
                        text.data(),
                        text.size()
                    );
                }
                for (std::uint32_t k = 0; k < used; ++k)
                {
                    std::string_view const dname = options.dlls[dll_order[k]];
                    std::memcpy(b + dll_name[k], dname.data(), dname.size());
                }
                iat_start = blob_rva + first_iat;
                iat_size  = last_end - first_iat;
                dir_size  = desc_count * 20u;
            }

            bool apply_relocs(std::uint64_t base)
            {
                for (std::size_t m = 0; m < modules.size(); ++m)
                {
                    MCModule const& mc = *modules[m];
                    for (auto const& reloc : mc.relocs)
                    {
                        std::uint32_t dm     = 0;
                        std::uint32_t ds     = 0;
                        std::uint64_t target = 0;
                        std::uint8_t* place  = merged[reloc.section].data()
                                               + module_offset[m][reloc.section]
                                               + reloc.offset;
                        std::uint64_t const place_rva =
                            rva[reloc.section] + module_offset[m][reloc.section]
                            + reloc.offset;
                        if (resolve(
                                static_cast<std::uint32_t>(m),
                                reloc.symbol,
                                dm,
                                ds
                            ))
                        {
                            target = symbol_rva(dm, ds);
                            if (reloc.kind == RelocKind::SecRel)
                            {
                                target -= rva[def_symbol(dm, ds).section];
                            }
                        }
                        else
                        {
                            std::string_view const text =
                                mc.symbol_name(reloc.symbol);
                            bool const via_slot = text.starts_with("__imp_");
                            std::uint32_t const id =
                                via_slot ? names.intern(text.substr(6))
                                         : name_id(mc, reloc.symbol);
                            std::uint32_t const imp = import_for(id);
                            if (imp == invalid_id)
                            {
                                diag_emit(
                                    diag,
                                    DiagCode::LinkerUndefinedSymbol,
                                    std::format(
                                        "link: undefined symbol '{}'",
                                        text
                                    ),
                                    text
                                );
                                return false;
                            }
                            target = via_slot
                                         ? (import_blob_rva + imports[imp].iat)
                                         : (rva[static_cast<std::size_t>(
                                                SectionId::Text
                                            )]
                                            + stub_area + imp * stub_size);
                        }
                        if (reloc.kind == RelocKind::SecRel)
                        {
                            put32(
                                place,
                                static_cast<std::uint32_t>(
                                    static_cast<std::int32_t>(
                                        static_cast<std::int64_t>(target)
                                        + reloc.addend
                                    )
                                )
                            );
                        }
                        else if (reloc.kind == RelocKind::Abs64)
                        {
                            std::uint64_t const value =
                                base + target
                                + static_cast<std::uint64_t>(reloc.addend);
                            std::memcpy(place, &value, 8);
                        }
                        else
                        {
                            std::int64_t const delta =
                                static_cast<std::int64_t>(
                                    target
                                    + static_cast<std::uint64_t>(reloc.addend)
                                )
                                - static_cast<std::int64_t>(place_rva);
                            if (delta != static_cast<std::int32_t>(delta))
                            {
                                diag_emit(
                                    diag,
                                    DiagCode::BackendRelocationOverflow,
                                    std::format(
                                        "link: relocation to '{}' out of range",
                                        mc.symbol_name(reloc.symbol)
                                    )
                                );
                                return false;
                            }
                            put32(
                                place,
                                static_cast<std::uint32_t>(
                                    static_cast<std::int32_t>(delta)
                                )
                            );
                        }
                    }
                }
                return true;
            }

            [[nodiscard]] bool find_entry(
                std::string_view name,
                std::uint32_t&   dm,
                std::uint32_t&   ds
            )
            {
                std::uint32_t const id = names.intern(name);
                if (id >= defs.size() || !defs[id].valid)
                {
                    return false;
                }
                dm = defs[id].module;
                ds = defs[id].symbol;
                return true;
            }

            bool link_pe(ByteBuffer& out)
            {
                std::string_view const entry = options.entry.empty()
                                                   ? std::string_view("main")
                                                   : options.entry;
                std::uint64_t const    base  = options.image_base != 0
                                                   ? options.image_base
                                                   : 0x1'4000'0000ull;
                bool const             wrap  = (entry == "main");
                std::uint32_t          em    = 0;
                std::uint32_t          es    = 0;
                if (!find_entry(entry, em, es))
                {
                    diag_emit(
                        diag,
                        DiagCode::LinkerMissingEntryPoint,
                        std::format(
                            "link: entry symbol '{}' is not defined",
                            entry
                        ),
                        entry
                    );
                    return false;
                }
                if (!collect_imports(wrap))
                {
                    return false;
                }

                constexpr auto sec_text =
                    static_cast<std::size_t>(SectionId::Text);
                constexpr auto sec_rodata =
                    static_cast<std::size_t>(SectionId::RoData);
                constexpr auto sec_data =
                    static_cast<std::size_t>(SectionId::Data);
                constexpr auto sec_tls =
                    static_cast<std::size_t>(SectionId::Tls);
                constexpr auto sec_bss =
                    static_cast<std::size_t>(SectionId::Bss);

                stub_area = align_up_u32(merged_size[sec_text], 16u);
                std::uint32_t const stubs =
                    static_cast<std::uint32_t>(imports.size()) * stub_size;
                start_stub      = align_up_u32(stub_area + stubs, 16u);
                start_stub_size = wrap ? 32u : 0u;
                std::uint32_t const text_size = start_stub + start_stub_size;

                std::uint32_t const text_va = pe_section_align;
                std::uint32_t const rdata_va =
                    text_va + align_up_u32(text_size, pe_section_align);
                std::uint32_t const imports_at =
                    align_up_u32(merged_size[sec_rodata], 16u);

                ByteBuffer    blob;
                std::uint32_t iat_rva  = 0;
                std::uint32_t iat_size = 0;
                std::uint32_t dir_size = 0;
                build_imports(
                    rdata_va + imports_at,
                    blob,
                    iat_rva,
                    iat_size,
                    dir_size
                );

                std::uint32_t const rdata_size =
                    imports_at + static_cast<std::uint32_t>(blob.size());
                std::uint32_t const data_va = rdata_va
                                              + align_up_u32(
                                                  rdata_size ? rdata_size : 1u,
                                                  pe_section_align
                                              );
                std::uint32_t const tls_at =
                    align_up_u32(merged_size[sec_data], merged_align[sec_tls]);
                std::uint32_t const data_file =
                    merged_size[sec_tls] != 0 ? (tls_at + merged_size[sec_tls])
                                              : merged_size[sec_data];
                std::uint32_t const bss_at =
                    align_up_u32(data_file, merged_align[sec_bss]);
                std::uint32_t const data_size = bss_at + merged_size[sec_bss];

                rva[sec_text]                  = text_va;
                rva[sec_rodata]                = rdata_va;
                rva[sec_data]                  = data_va;
                rva[sec_tls]                   = data_va + tls_at;
                rva[sec_bss]                   = data_va + bss_at;
                import_blob_rva                = rdata_va + imports_at;
                std::uint32_t const image_size = data_va
                                                 + align_up_u32(
                                                     data_size ? data_size : 1u,
                                                     pe_section_align
                                                 );

                ByteBuffer text;
                text.push_bytes(merged[sec_text].view());
                text.push_zeros(text_size - text.size());
                for (std::size_t i = 0; i < imports.size(); ++i)
                {
                    std::uint8_t* stub =
                        text.data() + stub_area + i * stub_size;
                    std::uint32_t const slot_rva =
                        rdata_va + imports_at + imports[i].iat;
                    std::uint32_t const stub_rva =
                        text_va + stub_area
                        + static_cast<std::uint32_t>(i) * stub_size;
                    stub[0] = 0xFF;
                    stub[1] = 0x25;
                    put32(stub + 2, slot_rva - (stub_rva + 6u));
                    stub[6] = 0xCC;
                    stub[7] = 0xCC;
                }
                if (wrap)
                {
                    std::uint8_t* const code     = text.data() + start_stub;
                    std::uint32_t const code_rva = text_va + start_stub;
                    auto const          main_rva =
                        static_cast<std::uint32_t>(symbol_rva(em, es));
                    std::uint32_t const exit_id  = names.intern("ExitProcess");
                    std::uint32_t const exit_imp = import_for(exit_id);
                    if (exit_imp == invalid_id)
                    {
                        diag_emit(
                            diag,
                            DiagCode::LinkerMissingLibrary,
                            "link: ExitProcess not found in the import "
                            "libraries",
                            "kernel32.dll"
                        );
                        return false;
                    }
                    code[0] = 0x48;
                    code[1] = 0x83;
                    code[2] = 0xEC;
                    code[3] = 0x28;
                    code[4] = 0xE8;
                    put32(code + 5, main_rva - (code_rva + 9u));
                    code[9]  = 0x89;
                    code[10] = 0xC1;
                    code[11] = 0xFF;
                    code[12] = 0x15;
                    put32(
                        code + 13,
                        rdata_va + imports_at + imports[exit_imp].iat
                            - (code_rva + 17u)
                    );
                    code[17] = 0xCC;
                }

                if (!apply_relocs(base))
                {
                    return false;
                }
                std::memcpy(
                    text.data(),
                    merged[sec_text].data(),
                    merged_size[sec_text]
                );

                std::uint32_t const text_raw =
                    align_up_u32(text_size, pe_file_align);
                std::uint32_t const rdata_raw =
                    align_up_u32(rdata_size, pe_file_align);
                std::uint32_t const data_raw =
                    align_up_u32(data_file, pe_file_align);

                ByteBuffer    datablob;
                std::uint32_t tls_dir_rva = 0;
                datablob.push_bytes(merged[sec_data].view());
                if (merged_size[sec_tls] != 0)
                {
                    datablob.push_zeros(tls_at - merged_size[sec_data]);
                    datablob.push_bytes(merged[sec_tls].view());
                    std::uint32_t tm = 0;
                    std::uint32_t ts = 0;
                    if (find_entry("_tls_used", tm, ts))
                    {
                        tls_dir_rva =
                            static_cast<std::uint32_t>(symbol_rva(tm, ts));
                    }
                }

                std::uint32_t const entry_rva =
                    wrap ? (text_va + start_stub)
                         : static_cast<std::uint32_t>(symbol_rva(em, es));
                std::uint32_t const sections  = 1u + (rdata_size != 0 ? 1u : 0u)
                                                + (data_size != 0 ? 1u : 0u);
                std::uint32_t const raw_text  = pe_header_size;
                std::uint32_t const raw_rdata = raw_text + text_raw;
                std::uint32_t const raw_data  = raw_rdata + rdata_raw;

                std::uint8_t dos[64]{'M', 'Z'};
                put32(dos + 0x3C, 0x40u);
                out.push_bytes(dos, 64);
                out.push_bytes("PE\0\0", 4);
                out.push_u16(0x8664);
                out.push_u16(static_cast<std::uint16_t>(sections));
                out.push_u32(0);
                out.push_u32(0);
                out.push_u32(0);
                out.push_u16(240);
                out.push_u16(0x0022);
                out.push_u16(0x20B);
                out.push_u8(14);
                out.push_u8(0);
                out.push_u32(text_raw);
                out.push_u32(rdata_raw + data_raw);
                out.push_u32(0);
                out.push_u32(entry_rva);
                out.push_u32(text_va);
                out.push_u64(base);
                out.push_u32(pe_section_align);
                out.push_u32(pe_file_align);
                out.push_u16(6);
                out.push_u16(0);
                out.push_u16(0);
                out.push_u16(0);
                out.push_u16(6);
                out.push_u16(0);
                out.push_u32(0);
                out.push_u32(image_size);
                out.push_u32(pe_header_size);
                out.push_u32(0);
                out.push_u16(options.gui_subsystem ? 2 : 3);
                out.push_u16(0x8100);
                out.push_u64(
                    options.stack_reserve != 0 ? options.stack_reserve
                                               : 0x1000000ull
                );
                out.push_u64(0x1000);
                out.push_u64(0x100000);
                out.push_u64(0x1000);
                out.push_u32(0);
                out.push_u32(16);
                for (std::uint32_t d = 0; d < 16u; ++d)
                {
                    std::uint32_t drva  = 0;
                    std::uint32_t dsize = 0;
                    if (d == 1u && dir_size != 0)
                    {
                        drva  = rdata_va + imports_at;
                        dsize = dir_size;
                    }
                    else if (d == 9u && tls_dir_rva != 0)
                    {
                        drva  = tls_dir_rva;
                        dsize = 0x28;
                    }
                    else if (d == 12u && iat_size != 0)
                    {
                        drva  = iat_rva;
                        dsize = iat_size;
                    }
                    out.push_u32(drva);
                    out.push_u32(dsize);
                }

                struct SecHdr
                {
                    std::string_view name;
                    std::uint32_t    vsize;
                    std::uint32_t    va;
                    std::uint32_t    rsize;
                    std::uint32_t    raw;
                    std::uint32_t    flags;
                };

                std::array<SecHdr, 3> const hdr{{
                    {".text",
                     text_size,
                     text_va,
                     text_raw,
                     raw_text,
                     0x60000020u},
                    {".rdata",
                     rdata_size,
                     rdata_va,
                     rdata_raw,
                     raw_rdata,
                     0x40000040u},
                    {".data",
                     data_size,
                     data_va,
                     data_raw,
                     raw_data,
                     0xC0000040u},
                }};
                for (std::size_t i = 0; i < 3; ++i)
                {
                    if ((i == 1 && rdata_size == 0)
                        || (i == 2 && data_size == 0))
                    {
                        continue;
                    }
                    char name[8]{};
                    std::memcpy(name, hdr[i].name.data(), hdr[i].name.size());
                    out.push_bytes(name, 8);
                    out.push_u32(hdr[i].vsize);
                    out.push_u32(hdr[i].va);
                    out.push_u32(hdr[i].rsize);
                    out.push_u32(hdr[i].rsize != 0 ? hdr[i].raw : 0u);
                    out.push_u32(0);
                    out.push_u32(0);
                    out.push_u32(0);
                    out.push_u32(hdr[i].flags);
                }
                out_pad_to(out, raw_text);
                out.push_bytes(text.data(), text_size);
                out_pad_to(out, raw_text + text_raw);
                if (rdata_size != 0)
                {
                    out.push_bytes(
                        merged[sec_rodata].data(),
                        merged_size[sec_rodata]
                    );
                    out_pad_to(out, raw_rdata + imports_at);
                    out.push_bytes(blob.view());
                    out_pad_to(out, raw_rdata + rdata_raw);
                }
                if (data_raw != 0)
                {
                    out.push_bytes(datablob.view());
                    out_pad_to(out, raw_data + data_raw);
                }
                return true;
            }

            bool link_flat(ByteBuffer& out)
            {
                constexpr std::array<SectionId, mc_section_count> order{
                    SectionId::Text,
                    SectionId::RoData,
                    SectionId::Data,
                    SectionId::Tls,
                    SectionId::Bss
                };
                std::uint32_t em = 0;
                std::uint32_t es = 0;
                if (!options.entry.empty())
                {
                    if (!find_entry(options.entry, em, es))
                    {
                        diag_emit(
                            diag,
                            DiagCode::LinkerMissingEntryPoint,
                            std::format(
                                "link: entry symbol '{}' is not defined",
                                options.entry
                            ),
                            options.entry
                        );
                        return false;
                    }
                    flat_header = 16;
                }
                std::uint32_t cursor = flat_header;
                for (SectionId id : order)
                {
                    auto const idx = static_cast<std::size_t>(id);
                    cursor         = align_up_u32(cursor, merged_align[idx]);
                    rva[idx]       = cursor;
                    cursor += merged_size[idx];
                }
                if (!apply_relocs(options.image_base))
                {
                    return false;
                }
                if (flat_header != 0)
                {
                    std::uint8_t jump[16];
                    std::memset(jump, 0xCC, sizeof(jump));
                    auto const target =
                        static_cast<std::uint32_t>(symbol_rva(em, es));
                    jump[0] = 0xE9;
                    put32(jump + 1, target - 5u);
                    out.push_bytes(jump, 16);
                }
                for (std::size_t i = 0; i < 4; ++i)
                {
                    auto const idx = static_cast<std::size_t>(order[i]);
                    out_pad_to(out, static_cast<std::size_t>(rva[idx]));
                    out.push_bytes(merged[idx].data(), merged_size[idx]);
                }
                if (options.flat_include_bss)
                {
                    constexpr auto sec_bss =
                        static_cast<std::size_t>(SectionId::Bss);
                    out_pad_to(
                        out,
                        static_cast<std::size_t>(
                            rva[sec_bss] + merged_size[sec_bss]
                        )
                    );
                }
                return true;
            }
        };
    }  // namespace detail

    inline bool link_modules(
        std::span<MCModule const* const> modules,
        LinkOptions const&               options,
        ByteBuffer&                      out,
        Diag*                            diag = nullptr
    )
    {
        if (modules.empty())
        {
            diag_error_msg(diag, "link: no input", DiagCode::LinkerLinkFailed);
            return false;
        }
        LinkOptions                   effective = options;
        std::vector<std::string_view> dlls;
        if (options.format == LinkFormat::PE
            && (options.entry.empty() || options.entry == "main")
            && std::ranges::none_of(options.dlls, detail::is_kernel32))
        {
            dlls.assign(options.dlls.begin(), options.dlls.end());
            dlls.push_back("kernel32.dll");
            effective.dlls = dlls;
        }
        detail::Linker l{modules, effective, diag};
        l.merge_sections();
        if (!l.collect_definitions())
        {
            return false;
        }
        return options.format == LinkFormat::PE ? l.link_pe(out)
                                                : l.link_flat(out);
    }

}  // namespace light::codegen
