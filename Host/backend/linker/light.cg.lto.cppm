export module light.cg.lto;

import std;
export import light.cg.ir;
export import light.cg.opt;
export import light.cg.x64.archdb;

export namespace light::codegen
{
    // ---- Binary Micro-IR Bitcode ("LMIR") -----------------------------------
    // Deterministic, host-pointer-free wire format for streaming/deferred LTO.

    [[nodiscard]] inline ByteBuffer encode_mir(Module const& module)
    {
        ByteBuffer b;
        b.push_bytes("LMIR", 4);
        b.push_u32(1u);  // format version

        // Strings.
        std::uint32_t const nstr = module.names.count();
        b.push_u32(nstr);
        for (std::uint32_t i = 0; i < nstr; ++i)
        {
            std::string_view const s = module.names.get(i);
            b.push_u32(static_cast<std::uint32_t>(s.size()));
            b.push_text(s);
        }

        // Symbols.
        b.push_u32(static_cast<std::uint32_t>(module.symbols.size()));
        for (auto const& sym : module.symbols)
        {
            b.push_u32(sym.name);
            b.push_u8(static_cast<std::uint8_t>(sym.kind));
            b.push_u8(static_cast<std::uint8_t>(sym.binding));
            b.push_u8(static_cast<std::uint8_t>(sym.section));
            b.push_u8(sym.defined ? 1u : 0u);
            b.push_u32(sym.size);
            b.push_u32(sym.align);
            b.push_u32(sym.data_offset);
            b.push_u32(sym.func_index);
        }

        // Data pool & data relocs.
        b.push_u32(static_cast<std::uint32_t>(module.data.size()));
        b.push_bytes(module.data.view());
        b.push_u32(static_cast<std::uint32_t>(module.relocs.size()));
        for (auto const& r : module.relocs)
        {
            b.push_u32(r.owner);
            b.push_u32(r.offset);
            b.push_u32(r.target);
            b.push_u64(static_cast<std::uint64_t>(r.addend));
            b.push_u32(r.pc32 ? 1u : 0u);
        }

        // Functions.
        b.push_u32(static_cast<std::uint32_t>(module.funcs.size()));
        for (auto const& fn : module.funcs)
        {
            b.push_u32(fn->symbol);
            b.push_u8(static_cast<std::uint8_t>(fn->ret_type));
            b.push_u8((fn->variadic ? 1u : 0u) | (fn->msabi ? 2u : 0u));
            b.push_u32(fn->param_count);

            b.push_u32(static_cast<std::uint32_t>(fn->values.size()));
            for (auto const& vi : fn->values)
            {
                b.push_u8(static_cast<std::uint8_t>(vi.type));
                b.push_u32(vi.def);
            }

            b.push_u32(static_cast<std::uint32_t>(fn->insts.size()));
            for (auto const& ins : fn->insts)
            {
                b.push_u8(static_cast<std::uint8_t>(ins.op));
                b.push_u8(static_cast<std::uint8_t>(ins.type));
                b.push_u8(ins.cc);
                b.push_u8(ins.flags);
                b.push_u32(ins.dst);
                b.push_u32(ins.a);
                b.push_u32(ins.b);
                b.push_u32(ins.c);
                b.push_u64(static_cast<std::uint64_t>(ins.imm));
            }

            b.push_u32(static_cast<std::uint32_t>(fn->blocks.size()));
            for (auto const& blk : fn->blocks)
            {
                b.push_u32(static_cast<std::uint32_t>(blk.insts.size()));
                for (InstId id : blk.insts)
                {
                    b.push_u32(id);
                }
            }

            b.push_u32(static_cast<std::uint32_t>(fn->operands.size()));
            for (std::uint32_t op : fn->operands)
            {
                b.push_u32(op);
            }
        }
        return b;
    }

    [[nodiscard]] inline std::unique_ptr<Module> decode_mir(
        std::span<std::uint8_t const> bytes,
        Diag*                         diag = nullptr
    )
    {
        std::size_t pos = 0;
        bool        bad = false;

        auto need = [&](std::size_t n) noexcept -> bool
        {
            if (n > bytes.size() - pos)
            {
                bad = true;
                return false;
            }
            return true;
        };
        auto u8 = [&]() noexcept -> std::uint8_t
        {
            return need(1) ? bytes[pos++] : 0u;
        };
        auto u32 = [&]() noexcept -> std::uint32_t
        {
            if (!need(4))
            {
                return 0u;
            }
            std::uint32_t v = 0;
            std::memcpy(&v, bytes.data() + pos, 4);
            pos += 4;
            return v;
        };
        auto u64 = [&]() noexcept -> std::uint64_t
        {
            if (!need(8))
            {
                return 0ull;
            }
            std::uint64_t v = 0;
            std::memcpy(&v, bytes.data() + pos, 8);
            pos += 8;
            return v;
        };

        if (!need(8) || std::memcmp(bytes.data(), "LMIR", 4) != 0)
        {
            diag_emit(
                diag,
                DiagCode::LinkerInvalidObjectFile,
                "invalid LMIR bitcode header",
                "LMIR"
            );
            return nullptr;
        }
        pos = 4;
        if (u32() != 1u)
        {
            diag_emit(
                diag,
                DiagCode::LinkerIncompatibleLto,
                "unsupported LMIR bitcode version"
            );
            return nullptr;
        }

        auto mod = std::make_unique<Module>();

        std::uint32_t const nstr = u32();
        for (std::uint32_t i = 0; i < nstr && !bad; ++i)
        {
            std::uint32_t const len = u32();
            if (!need(len))
            {
                break;
            }
            (void)mod->names.intern(
                {reinterpret_cast<char const*>(bytes.data() + pos), len}
            );
            pos += len;
        }

        std::uint32_t const nsym = u32();
        mod->symbols.reserve(nsym);
        for (std::uint32_t i = 0; i < nsym && !bad; ++i)
        {
            SymbolInfo s{};
            s.name        = u32();
            s.kind        = static_cast<SymKind>(u8());
            s.binding     = static_cast<Binding>(u8());
            s.section     = static_cast<DataSec>(u8());
            s.defined     = u8() != 0;
            s.size        = u32();
            s.align       = u32();
            s.data_offset = u32();
            s.func_index  = u32();
            mod->symbols.push_back(s);
        }

        std::uint32_t const data_len = u32();
        if (need(data_len))
        {
            mod->data.push_bytes(bytes.data() + pos, data_len);
            pos += data_len;
        }

        std::uint32_t const nrel = u32();
        mod->relocs.reserve(nrel);
        for (std::uint32_t i = 0; i < nrel && !bad; ++i)
        {
            DataReloc r{};
            r.owner  = u32();
            r.offset = u32();
            r.target = u32();
            r.addend = static_cast<std::int64_t>(u64());
            r.pc32   = u32() != 0;
            mod->relocs.push_back(r);
        }

        std::uint32_t const nfn = u32();
        mod->funcs.reserve(nfn);
        for (std::uint32_t i = 0; i < nfn && !bad; ++i)
        {
            auto fn         = std::make_unique<Func>();
            fn->symbol      = u32();
            fn->ret_type    = static_cast<Type>(u8());
            auto const conventions = u8();
            fn->variadic = (conventions & 1u) != 0;
            fn->msabi = (conventions & 2u) != 0;
            fn->param_count = u32();

            std::uint32_t const nv = u32();
            fn->values.reserve(nv);
            for (std::uint32_t j = 0; j < nv && !bad; ++j)
            {
                Type const   t = static_cast<Type>(u8());
                InstId const d = u32();
                fn->values.push_back(ValueInfo{t, d});
            }

            std::uint32_t const ni = u32();
            fn->insts.reserve(ni);
            for (std::uint32_t j = 0; j < ni && !bad; ++j)
            {
                Inst ins{};
                ins.op    = static_cast<Op>(u8());
                ins.type  = static_cast<Type>(u8());
                ins.cc    = u8();
                ins.flags = u8();
                ins.dst   = u32();
                ins.a     = u32();
                ins.b     = u32();
                ins.c     = u32();
                ins.imm   = static_cast<std::int64_t>(u64());
                fn->insts.push_back(ins);
            }

            std::uint32_t const nb = u32();
            fn->blocks.resize(nb);
            for (std::uint32_t b = 0; b < nb && !bad; ++b)
            {
                std::uint32_t const bi = u32();
                fn->blocks[b].insts.reserve(bi);
                for (std::uint32_t k = 0; k < bi && !bad; ++k)
                {
                    fn->blocks[b].insts.push_back(u32());
                }
            }

            std::uint32_t const nop = u32();
            fn->operands.reserve(nop);
            for (std::uint32_t j = 0; j < nop && !bad; ++j)
            {
                fn->operands.push_back(u32());
            }
            mod->funcs.push_back(std::move(fn));
        }

        if (bad)
        {
            diag_emit(
                diag,
                DiagCode::LinkerInvalidObjectFile,
                "truncated LMIR bitcode",
                "LMIR"
            );
            return nullptr;
        }
        return mod;
    }

    // ---- Streaming Deferred LTO Session -------------------------------------
    // Accepts incremental Micro-IR units as they stream out of the frontend,
    // enriches them with semantic/visibility/readonly facts without blocking,
    // and performs global merging + internalization + Whole-Program DCE +
    // cross-module optimization at link time.

    struct LtoEnrichment
    {
        std::vector<std::string> export_roots;
        std::vector<std::string> readonly_globals;
        std::vector<std::string> hot_functions;
    };

    struct LtoUnitSummary
    {
        std::uint64_t            unit_id  = 0;
        std::uint64_t            revision = 0;
        std::vector<std::string> defined_globals;
        std::vector<std::string> undefined_symbols;
    };

    struct LtoOptions
    {
        OptLevel       opt_level         = OptLevel::O3;
        x64::CpuTarget cpu               = x64::CpuTarget::Generic;
        bool           internalize       = true;
        bool           whole_program_dce = true;
        std::string    entry_symbol      = "main";
        bool           strip_dead_data   = false;
    };

    class LtoSession
    {
      public:

        struct UnitRecord
        {
            std::uint64_t           unit_id  = 0;
            std::uint64_t           revision = 0;
            std::unique_ptr<Module> module;
            LtoEnrichment           enrichment;
            LtoUnitSummary          summary;
        };

        // Submit or update a streaming Micro-IR unit.
        void submit_unit(
            std::uint64_t           unit_id,
            std::unique_ptr<Module> mod,
            std::uint64_t           revision = 1
        )
        {
            UnitRecord rec{};
            rec.unit_id  = unit_id;
            rec.revision = revision;
            rec.summary  = build_summary(unit_id, revision, *mod);
            rec.module   = std::move(mod);
            for (auto& existing : units_)
            {
                if (existing.unit_id == unit_id)
                {
                    rec.enrichment = std::move(existing.enrichment);
                    existing       = std::move(rec);
                    return;
                }
            }
            units_.push_back(std::move(rec));
        }

        // Submit a serialized LMIR bitcode blob.
        bool submit_bitcode(
            std::uint64_t                 unit_id,
            std::span<std::uint8_t const> bitcode,
            std::uint64_t                 revision = 1,
            Diag*                         diag     = nullptr
        )
        {
            auto mod = decode_mir(bitcode, diag);
            if (!mod)
            {
                return false;
            }
            submit_unit(unit_id, std::move(mod), revision);
            return true;
        }

        // Incrementally enrich a deferred unit (or global session) with
        // semantic facts discovered later in the streaming pipeline.
        void enrich_unit(std::uint64_t unit_id, LtoEnrichment facts)
        {
            for (auto& u : units_)
            {
                if (u.unit_id == unit_id)
                {
                    append_enrichment(u.enrichment, std::move(facts));
                    return;
                }
            }
            append_enrichment(global_enrichment_, std::move(facts));
        }

        void add_export_root(std::string name)
        {
            global_enrichment_.export_roots.push_back(std::move(name));
        }

        [[nodiscard]] std::size_t unit_count() const noexcept
        {
            return units_.size();
        }

        // Global LTO stage: merges all units, applies enrichments, internalizes
        // non-exported symbols, runs Whole-Program DCE, and executes the
        // 4-level optimizer across the merged whole program!
        [[nodiscard]] std::unique_ptr<Module> materialize_merged(
            LtoOptions const& options = {},
            Diag*             diag    = nullptr
        ) const
        {
            if (units_.empty())
            {
                diag_emit(
                    diag,
                    DiagCode::LinkerLinkFailed,
                    "LTO session has no units",
                    "no units"
                );
                return nullptr;
            }

            auto merged = std::make_unique<Module>();

            // Collect all export roots and readonly-global promotions.
            std::unordered_set<std::string> exports;
            std::unordered_set<std::string> readonly_set;
            if (!options.entry_symbol.empty())
            {
                exports.insert(options.entry_symbol);
            }
            auto absorb = [&](LtoEnrichment const& e)
            {
                for (auto const& r : e.export_roots)
                {
                    exports.insert(r);
                }
                for (auto const& g : e.readonly_globals)
                {
                    readonly_set.insert(g);
                }
            };
            absorb(global_enrichment_);
            for (auto const& u : units_)
            {
                absorb(u.enrichment);
            }

            // Merge each unit into `merged`.
            for (std::size_t ui = 0; ui < units_.size(); ++ui)
            {
                Module const&         src = *units_[ui].module;
                std::vector<SymbolId> sym_map(src.symbols.size(), invalid_id);

                // First map symbols (local symbols get unit-qualified names to
                // prevent cross-unit collisions).
                for (SymbolId s = 0; s < src.symbols.size(); ++s)
                {
                    SymbolInfo const& si   = src.symbols[s];
                    std::string_view  name = src.symbol_name(s);
                    if (si.defined && si.binding == Binding::Local)
                    {
                        std::string mangled = std::format(
                            "__lto_u{}_{}",
                            units_[ui].unit_id,
                            name
                        );
                        sym_map[s] = merged->symbol(mangled);
                    }
                    else
                    {
                        sym_map[s] = merged->symbol(name);
                    }
                }

                // Merge data symbols.
                std::vector<bool> skipped_data(src.symbols.size(), false);
                for (SymbolId s = 0; s < src.symbols.size(); ++s)
                {
                    SymbolInfo const& si = src.symbols[s];
                    if (si.kind != SymKind::Data || !si.defined)
                    {
                        continue;
                    }
                    SymbolId const   dst_sym = sym_map[s];
                    SymbolInfo&      di      = merged->symbols[dst_sym];
                    std::string_view name    = src.symbol_name(s);
                    if (di.defined)
                    {
                        if (di.binding != Binding::Weak
                            && si.binding != Binding::Weak)
                        {
                            diag_emit(
                                diag,
                                DiagCode::LinkerDuplicateSymbol,
                                std::format("lto: duplicate symbol '{}'", name),
                                name
                            );
                            return nullptr;
                        }
                        if (di.binding != Binding::Weak
                            || si.binding == Binding::Weak)
                        {
                            skipped_data[s] = true;
                            continue;  // keep existing strong or first weak def
                        }
                    }
                    DataSec sec = si.section;
                    if (sec == DataSec::RW
                        && readonly_set.contains(std::string(name)))
                    {
                        sec = DataSec::RO;
                    }
                    di.kind    = SymKind::Data;
                    di.defined = true;
                    di.binding = si.binding;
                    di.section = sec;
                    di.size    = si.size;
                    di.align   = si.align;
                    if (sec != DataSec::BSS)
                    {
                        merged->data.align(si.align < 16u ? si.align : 16u);
                        di.data_offset =
                            static_cast<std::uint32_t>(merged->data.size());
                        merged->data.push_bytes(
                            src.data.data() + si.data_offset,
                            si.size
                        );
                    }
                }

                // Merge data relocations.
                for (auto const& rel : src.relocs)
                {
                    if (rel.owner < skipped_data.size()
                        && skipped_data[rel.owner])
                    {
                        continue;
                    }
                    merged->add_data_reloc(
                        sym_map[rel.owner],
                        rel.offset,
                        sym_map[rel.target],
                        rel.addend,
                        rel.pc32
                    );
                }

                // Merge functions.
                for (auto const& fn : src.funcs)
                {
                    SymbolId const    src_sym = fn->symbol;
                    SymbolInfo const& si      = src.symbols[src_sym];
                    SymbolId const    dst_sym = sym_map[src_sym];
                    SymbolInfo&       di      = merged->symbols[dst_sym];
                    std::string_view  name    = src.symbol_name(src_sym);

                    if (di.defined)
                    {
                        if (di.binding != Binding::Weak
                            && si.binding != Binding::Weak)
                        {
                            diag_emit(
                                diag,
                                DiagCode::LinkerDuplicateSymbol,
                                std::format(
                                    "lto: duplicate function '{}'",
                                    name
                                ),
                                name
                            );
                            return nullptr;
                        }
                        if (di.binding != Binding::Weak
                            || si.binding == Binding::Weak)
                        {
                            continue;
                        }
                    }

                    auto cloned    = std::make_unique<Func>(*fn);
                    cloned->symbol = dst_sym;
                    for (auto& inst : cloned->insts)
                    {
                        if (inst.op == Op::SymAddr && inst.imm >= 0
                            && static_cast<std::size_t>(inst.imm)
                                   < sym_map.size())
                        {
                            inst.imm =
                                sym_map[static_cast<std::size_t>(inst.imm)];
                        }
                        else if (
                            inst.op == Op::Call && inst.imm >= 0
                            && static_cast<std::size_t>(inst.imm)
                                   < sym_map.size()
                        )
                        {
                            inst.imm =
                                sym_map[static_cast<std::size_t>(inst.imm)];
                        }
                    }

                    di.kind    = SymKind::Func;
                    di.defined = true;
                    di.binding = si.binding;
                    di.func_index =
                        static_cast<std::uint32_t>(merged->funcs.size());
                    merged->funcs.push_back(std::move(cloned));
                }

                // Propagate external function declarations.
                for (SymbolId s = 0; s < src.symbols.size(); ++s)
                {
                    if (src.symbols[s].kind == SymKind::Func
                        && merged->symbols[sym_map[s]].kind == SymKind::Unknown)
                    {
                        merged->symbols[sym_map[s]].kind = SymKind::Func;
                    }
                }
            }

            // Internalize non-exported symbols (enables single-caller inlining
            // and Whole-Program DCE!).
            if (options.internalize && !exports.empty())
            {
                for (SymbolId s = 0; s < merged->symbols.size(); ++s)
                {
                    SymbolInfo& si = merged->symbols[s];
                    if (si.defined && si.binding != Binding::Local)
                    {
                        std::string_view const name = merged->symbol_name(s);
                        if (!exports.contains(std::string(name)))
                        {
                            si.binding = Binding::Local;
                        }
                    }
                }
            }

            // Whole-Program Optimization (cross-module devirt, inlining, GVN,
            // LICM, TCO, SLP vectorization).
            if (!optimize_module(*merged, options.opt_level, options.cpu))
            {
                diag_emit(
                    diag,
                    DiagCode::BackendEmissionFailed,
                    "LTO optimization failed"
                );
                return nullptr;
            }

            // Whole-Program DCE: drop unreachable internal functions.
            if (options.whole_program_dce && !exports.empty())
            {
                std::vector<std::uint8_t> live(merged->symbols.size(), 0u);
                std::vector<SymbolId>     work;
                for (SymbolId s = 0; s < merged->symbols.size(); ++s)
                {
                    if (merged->symbols[s].defined
                        && (merged->symbols[s].binding != Binding::Local
                            || exports.contains(
                                std::string(merged->symbol_name(s))
                            )))
                    {
                        live[s] = 1;
                        work.push_back(s);
                    }
                }
                // With a closed set of entry points, relocations are edges
                // from their owners. Rooting every target retains entire
                // unused SDK vtables and their transitive dependencies.
                if (!options.strip_dead_data)
                {
                    for (auto const& rel : merged->relocs)
                    {
                        if (rel.target < live.size() && !live[rel.target])
                        {
                            live[rel.target] = 1;
                            work.push_back(rel.target);
                        }
                    }
                }
                while (!work.empty())
                {
                    SymbolId const sym = work.back();
                    work.pop_back();
                    if (Func const* fn = merged->function_of(sym))
                    {
                        for (auto const& blk : fn->blocks)
                        {
                            for (InstId id : blk.insts)
                            {
                                Inst const& ins = fn->insts[id];
                                if ((ins.op == Op::Call
                                     || ins.op == Op::SymAddr)
                                    && ins.imm >= 0
                                    && static_cast<std::size_t>(ins.imm)
                                           < live.size())
                                {
                                    auto const target =
                                        static_cast<SymbolId>(ins.imm);
                                    if (!live[target])
                                    {
                                        live[target] = 1;
                                        work.push_back(target);
                                    }
                                }
                            }
                        }
                    }
                    for (auto const& rel : merged->relocs)
                    {
                        if (rel.owner == sym && rel.target < live.size()
                            && !live[rel.target])
                        {
                            live[rel.target] = 1;
                            work.push_back(rel.target);
                        }
                    }
                }

                std::vector<std::unique_ptr<Func>> kept_funcs;
                kept_funcs.reserve(merged->funcs.size());
                for (auto& fn : merged->funcs)
                {
                    SymbolId const s = fn->symbol;
                    if (live[s])
                    {
                        merged->symbols[s].func_index =
                            static_cast<std::uint32_t>(kept_funcs.size());
                        kept_funcs.push_back(std::move(fn));
                    }
                    else
                    {
                        merged->symbols[s].defined    = false;
                        merged->symbols[s].func_index = invalid_id;
                    }
                }
                merged->funcs = std::move(kept_funcs);
                if (options.strip_dead_data)
                {
                    std::erase_if(merged->relocs, [&](auto const& Rel)
                    {
                        return Rel.owner < live.size() && !live[Rel.owner];
                    });
                    for (SymbolId Id = 0; Id < live.size(); ++Id)
                    {
                        auto& Info = merged->symbols[Id];
                        if (!live[Id] && Info.kind == SymKind::Data)
                            Info.defined = false;
                    }
                }
            }

            return merged;
        }

      private:

        static LtoUnitSummary build_summary(
            std::uint64_t unit_id,
            std::uint64_t revision,
            Module const& mod
        )
        {
            LtoUnitSummary s{};
            s.unit_id  = unit_id;
            s.revision = revision;
            for (SymbolId id = 0; id < mod.symbols.size(); ++id)
            {
                auto const& si = mod.symbols[id];
                if (si.defined && si.binding != Binding::Local)
                {
                    s.defined_globals.emplace_back(mod.symbol_name(id));
                }
                else if (!si.defined)
                {
                    s.undefined_symbols.emplace_back(mod.symbol_name(id));
                }
            }
            return s;
        }

        static void append_enrichment(LtoEnrichment& dst, LtoEnrichment&& src)
        {
            dst.export_roots.insert(
                dst.export_roots.end(),
                std::make_move_iterator(src.export_roots.begin()),
                std::make_move_iterator(src.export_roots.end())
            );
            dst.readonly_globals.insert(
                dst.readonly_globals.end(),
                std::make_move_iterator(src.readonly_globals.begin()),
                std::make_move_iterator(src.readonly_globals.end())
            );
            dst.hot_functions.insert(
                dst.hot_functions.end(),
                std::make_move_iterator(src.hot_functions.begin()),
                std::make_move_iterator(src.hot_functions.end())
            );
        }

        std::vector<UnitRecord> units_;
        LtoEnrichment           global_enrichment_;
    };

}  // namespace light::codegen
